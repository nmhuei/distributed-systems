/*
 * client.c - TCP file transfer client (Practical Work 1)
 * Usage: ./client [host] [port]          (default localhost 2121)
 * Commands:
 *   /user <name>   /pass <password>
 *   /stor <path>   upload a local file
 *   /retr <name>   download into received/
 *   /list          list files on the server
 *   /quit
 *   anything else  chat message
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

#define CHUNK        4096
#define LINE_MAX_LEN 1024
#define RECV_DIR     "received"

static int g_sock = -1;

static int send_all(int fd, const void *buf, size_t len) {
    const char *p = buf;
    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int read_line(int fd, char *buf, int maxlen) {
    int i = 0;
    char c;
    while (i < maxlen - 1) {
        ssize_t n = read(fd, &c, 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return (int)n;
        buf[i++] = c;
        if (c == '\n') break;
    }
    buf[i] = '\0';
    return i;
}

static void strip(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = '\0';
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* Wait for a numbered reply. Chat lines ("MSG ...") that arrive first are
 * printed and skipped. Returns the 3-digit code; exits if the server is gone. */
static int wait_reply(char *buf, int maxlen) {
    for (;;) {
        if (read_line(g_sock, buf, maxlen) <= 0) {
            printf("[!] Connection closed by server\n");
            exit(1);
        }
        strip(buf);
        if (strncmp(buf, "MSG ", 4) == 0) { printf("[Server] %s\n", buf + 4); continue; }
        printf("<< %s\n", buf);
        return atoi(buf);
    }
}

/* Receive exactly size bytes from the socket into fp (or stdout). */
static long long recv_exact(FILE *fp, long long size) {
    char buf[CHUNK];
    long long got = 0;
    while (got < size) {
        size_t need = (size - got) < CHUNK ? (size_t)(size - got) : CHUNK;
        ssize_t n = recv(g_sock, buf, need, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        fwrite(buf, 1, (size_t)n, fp);
        got += n;
    }
    return got;
}

static void do_stor(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        printf("[!] Not a regular file: %s\n", path);
        return;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) { perror("fopen"); return; }

    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    if (strlen(name) > 255) { printf("[!] File name too long\n"); fclose(fp); return; }

    char line[LINE_MAX_LEN];
    snprintf(line, sizeof line, "STOR %.255s %lld\n", name, (long long)st.st_size);
    send_all(g_sock, line, strlen(line));
    if (wait_reply(line, sizeof line) != 150) { fclose(fp); return; }

    double t0 = now();
    char buf[CHUNK];
    size_t n;
    long long sent = 0;
    while ((n = fread(buf, 1, CHUNK, fp)) > 0) {
        if (send_all(g_sock, buf, n) < 0) { printf("[!] Send failed\n"); exit(1); }
        sent += (long long)n;
    }
    fclose(fp);

    if (wait_reply(line, sizeof line) == 226) {
        double dt = now() - t0;
        printf("[Client] Uploaded %lld bytes in %.3f ms (%.1f MB/s)\n",
               sent, dt * 1e3, dt > 0 ? sent / dt / 1e6 : 0.0);
    }
}

static void do_retr(const char *name) {
    char line[LINE_MAX_LEN];
    snprintf(line, sizeof line, "RETR %s\n", name);
    send_all(g_sock, line, strlen(line));
    if (wait_reply(line, sizeof line) != 150) return;
    long long size = atoll(line + 4);            /* "150 <size>" */

    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    char path[300];
    mkdir(RECV_DIR, 0755);
    snprintf(path, sizeof path, "%s/%.255s", RECV_DIR, base);
    FILE *fp = fopen(path, "wb");
    if (!fp) { perror("fopen"); exit(1); }        /* bytes are already coming */

    double t0 = now();
    long long got = recv_exact(fp, size);
    fclose(fp);
    if (got < size) { printf("[!] Connection lost after %lld bytes\n", got); exit(1); }

    if (wait_reply(line, sizeof line) == 226) {
        double dt = now() - t0;
        printf("[Client] Downloaded %lld bytes -> %s in %.3f ms (%.1f MB/s)\n",
               got, path, dt * 1e3, dt > 0 ? got / dt / 1e6 : 0.0);
    }
}

static void do_list(void) {
    char line[LINE_MAX_LEN];
    send_all(g_sock, "NLST\n", 5);
    if (wait_reply(line, sizeof line) != 150) return;
    recv_exact(stdout, atoll(line + 4));
    wait_reply(line, sizeof line);
}

static void simple_cmd(const char *verb, const char *arg) {
    char line[LINE_MAX_LEN];
    snprintf(line, sizeof line, "%s %s\n", verb, arg);
    send_all(g_sock, line, strlen(line));
    wait_reply(line, sizeof line);
}

/* Returns 1 when the client should exit. */
static int handle_input(char *in) {
    strip(in);
    if (in[0] == '\0') return 0;
    if (in[0] != '/') {                           /* chat */
        char msg[LINE_MAX_LEN + 8];
        snprintf(msg, sizeof msg, "MSG %s\n", in);
        send_all(g_sock, msg, strlen(msg));
        return 0;
    }
    if      (strncmp(in, "/user ", 6) == 0) simple_cmd("USER", in + 6);
    else if (strncmp(in, "/pass ", 6) == 0) simple_cmd("PASS", in + 6);
    else if (strncmp(in, "/stor ", 6) == 0) do_stor(in + 6);
    else if (strncmp(in, "/retr ", 6) == 0) do_retr(in + 6);
    else if (strcmp(in, "/list") == 0)      do_list();
    else if (strcmp(in, "/quit") == 0) {
        char line[LINE_MAX_LEN];
        send_all(g_sock, "QUIT\n", 5);
        wait_reply(line, sizeof line);
        return 1;
    } else {
        printf("Commands: /user /pass /stor /retr /list /quit, or type to chat\n");
    }
    return 0;
}

int main(int argc, char *argv[]) {
    const char *host = argc > 1 ? argv[1] : "localhost";
    int port = argc > 2 ? atoi(argv[2]) : 2121;
    setbuf(stdout, NULL);
    signal(SIGPIPE, SIG_IGN);

    struct hostent *he = gethostbyname(host);
    if (!he) { fprintf(stderr, "Unknown host: %s\n", host); return 1; }

    g_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (g_sock < 0) { perror("socket"); return 1; }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((unsigned short)port);
    memcpy(&addr.sin_addr, he->h_addr_list[0], (size_t)he->h_length);

    /* Disable Nagle: the last small chunk of a file must not wait for a delayed ACK. */
    int one = 1;
    setsockopt(g_sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);

    if (connect(g_sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
        perror("connect");
        return 1;
    }

    char line[LINE_MAX_LEN];
    if (wait_reply(line, sizeof line) == 421) {
        printf("[!] Server is busy, try again later\n");
        close(g_sock);
        return 1;
    }

    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        FD_SET(g_sock, &rfds);
        if (select(g_sock + 1, &rfds, NULL, NULL, NULL) < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }
        if (FD_ISSET(g_sock, &rfds)) {           /* unsolicited: chat or close */
            if (read_line(g_sock, line, sizeof line) <= 0) {
                printf("[!] Connection closed by server\n");
                break;
            }
            strip(line);
            if (strncmp(line, "MSG ", 4) == 0) printf("[Server] %s\n", line + 4);
            else                               printf("<< %s\n", line);
        }
        if (FD_ISSET(STDIN_FILENO, &rfds)) {
            int n = read_line(STDIN_FILENO, line, sizeof line);
            if (n <= 0) strcpy(line, "/quit");
            if (handle_input(line) || n <= 0) break;
        }
    }
    close(g_sock);
    return 0;
}
