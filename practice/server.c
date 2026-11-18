/*
 * server.c - TCP file transfer server (Practical Work 1)
 * One TCP connection carries text commands, chat and raw file bytes.
 * Usage: ./server [-d] [port]   (default port 2121; -d prints every protocol line)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#define DEFAULT_PORT 2121
#define CHUNK        4096
#define LINE_MAX_LEN 1024
#define SERVER_DIR   "server_files"

static int g_debug = 0;   /* -d: show every line and data block on the wire */

typedef struct {
    int  fd;            /* -1 when no client is connected */
    int  have_user;
    int  logged_in;
    char user[64];
} session_t;

/* send() may write fewer bytes than asked: loop until everything is out. */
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

static int reply(int fd, const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_debug) printf("[S->C] %s", buf);
    return send_all(fd, buf, (size_t)n);
}

/* -d: size, progress and first bytes of a raw data block. */
static void debug_data(const char *dir, const char *buf, size_t n, long long done, long long total) {
    if (!g_debug) return;
    printf("[%s] <data %zu bytes, %lld/%lld>", dir, n, done, total);
    for (size_t i = 0; i < n && i < 8; i++) printf(" %02x", (unsigned char)buf[i]);
    printf("%s\n", n > 8 ? " ..." : "");
}

/* Read one '\n'-terminated line, one byte at a time, so that no byte
 * after '\n' (e.g. the first byte of a file) is consumed.
 * Returns length, 0 on EOF, -1 on error. */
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

/* Only plain names inside SERVER_DIR: no '/', no "." or "..". */
static int valid_name(const char *name) {
    return name[0] != '\0' && strchr(name, '/') == NULL &&
           strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

/* Returns -1 when the connection is no longer usable. */
static int handle_stor(session_t *s, const char *name, long long fsize) {
    if (!s->logged_in)               return reply(s->fd, "530 Not logged in\n");
    if (!valid_name(name) || fsize < 0) return reply(s->fd, "553 File name not allowed\n");

    char path[512];
    snprintf(path, sizeof path, "%s/%s", SERVER_DIR, name);
    FILE *fp = fopen(path, "wb");
    if (!fp) return reply(s->fd, "550 Cannot create file\n");   /* before 150: client sends nothing */

    if (reply(s->fd, "150 Ready\n") < 0) { fclose(fp); return -1; }

    long long got = 0;
    int disk_ok = 1;
    char buf[CHUNK];
    while (got < fsize) {
        size_t need = (fsize - got) < CHUNK ? (size_t)(fsize - got) : CHUNK;
        ssize_t n = recv(s->fd, buf, need, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (disk_ok && fwrite(buf, 1, (size_t)n, fp) != (size_t)n) disk_ok = 0;
        got += n;                      /* keep draining to stay in sync */
        if (got == n || got == fsize) debug_data("C->S", buf, (size_t)n, got, fsize);
    }
    fclose(fp);

    if (got < fsize) {
        remove(path);
        printf("[Server] STOR '%s' aborted: %lld / %lld bytes\n", name, got, fsize);
        return -1;
    }
    if (!disk_ok) {
        remove(path);
        return reply(s->fd, "451 Local error in processing\n");
    }
    printf("[Server] STOR '%s': %lld bytes stored\n", name, got);
    return reply(s->fd, "226 Transfer complete\n");
}

static int handle_retr(session_t *s, const char *name) {
    if (!s->logged_in)     return reply(s->fd, "530 Not logged in\n");
    if (!valid_name(name)) return reply(s->fd, "553 File name not allowed\n");

    char path[512];
    snprintf(path, sizeof path, "%s/%s", SERVER_DIR, name);
    FILE *fp = fopen(path, "rb");
    struct stat st;
    if (!fp || fstat(fileno(fp), &st) != 0 || !S_ISREG(st.st_mode)) {
        if (fp) fclose(fp);
        return reply(s->fd, "550 File not found\n");
    }

    /* The client cannot know the size in advance: announce it in the 150 line. */
    if (reply(s->fd, "150 %lld\n", (long long)st.st_size) < 0) { fclose(fp); return -1; }

    char buf[CHUNK];
    size_t n;
    long long sent = 0;
    while ((n = fread(buf, 1, CHUNK, fp)) > 0) {
        if (send_all(s->fd, buf, n) < 0) { fclose(fp); return -1; }
        sent += (long long)n;
        if (sent == (long long)n || sent == st.st_size) debug_data("S->C", buf, n, sent, st.st_size);
    }
    fclose(fp);
    printf("[Server] RETR '%s': %lld bytes sent\n", name, sent);
    return reply(s->fd, "226 Transfer complete\n");
}

/* NLST reuses the RETR framing: "150 <size>", raw listing bytes, "226". */
static int handle_nlst(session_t *s) {
    if (!s->logged_in) return reply(s->fd, "530 Not logged in\n");

    char list[8192];
    size_t len = 0;
    DIR *d = opendir(SERVER_DIR);
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        char path[512];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", SERVER_DIR, e->d_name);
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        int w = snprintf(list + len, sizeof list - len, "%-32s %10lld\n",
                         e->d_name, (long long)st.st_size);
        if (w < 0 || (size_t)w >= sizeof list - len) break;
        len += (size_t)w;
    }
    if (d) closedir(d);

    if (reply(s->fd, "150 %zu\n", len) < 0 || send_all(s->fd, list, len) < 0) return -1;
    return reply(s->fd, "226 Transfer complete\n");
}

/* Returns -1 when the session must be closed. */
static int process_cmd(session_t *s, char *line) {
    strip(line);
    if (line[0] == '\0') return 0;

    if (strncmp(line, "MSG ", 4) == 0) {           /* chat: no reply */
        printf("[Client] %s\n", line + 4);
        return 0;
    }
    printf("[C->S] %s\n", strncmp(line, "PASS ", 5) == 0 ? "PASS ****" : line);

    char name[256];
    long long size;
    if (strncmp(line, "USER ", 5) == 0) {
        snprintf(s->user, sizeof s->user, "%.63s", line + 5);
        s->have_user = 1;
        s->logged_in = 0;
        return reply(s->fd, "331 Password required\n");
    }
    if (strncmp(line, "PASS ", 5) == 0) {
        if (!s->have_user) return reply(s->fd, "503 Login with USER first\n");
        s->logged_in = strcmp(s->user, "admin") == 0 && strcmp(line + 5, "123") == 0;
        return reply(s->fd, s->logged_in ? "230 Logged in\n" : "530 Login incorrect\n");
    }
    if (strncmp(line, "STOR ", 5) == 0) {
        if (sscanf(line + 5, "%255s %lld", name, &size) != 2)
            return reply(s->fd, "501 Syntax: STOR <name> <size>\n");
        return handle_stor(s, name, size);
    }
    if (strncmp(line, "RETR ", 5) == 0) {
        if (sscanf(line + 5, "%255s", name) != 1)
            return reply(s->fd, "501 Syntax: RETR <name>\n");
        return handle_retr(s, name);
    }
    if (strcmp(line, "NLST") == 0) return handle_nlst(s);
    if (strcmp(line, "QUIT") == 0) {
        reply(s->fd, "221 Goodbye\n");
        return -1;
    }
    return reply(s->fd, "500 Unknown command\n");
}

static void end_session(session_t *s, const char *why) {
    close(s->fd);
    printf("[Server] Session ended (%s)\n", why);
    memset(s, 0, sizeof *s);
    s->fd = -1;
}

int main(int argc, char *argv[]) {
    if (argc > 1 && strcmp(argv[1], "-d") == 0) { g_debug = 1; argc--; argv++; }
    int port = argc > 1 ? atoi(argv[1]) : DEFAULT_PORT;
    setbuf(stdout, NULL);
    signal(SIGPIPE, SIG_IGN);
    mkdir(SERVER_DIR, 0755);

    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) { perror("socket"); return 1; }
    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sfd, (struct sockaddr *)&addr, sizeof addr) < 0) { perror("bind"); return 1; }
    if (listen(sfd, 5) < 0) { perror("listen"); return 1; }
    printf("[Server] Listening on port %d\n", port);

    session_t s;
    memset(&s, 0, sizeof s);
    s.fd = -1;
    int stdin_open = 1;
    char line[LINE_MAX_LEN];

    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sfd, &rfds);                       /* always watch for new clients */
        int maxfd = sfd;
        if (s.fd >= 0)  { FD_SET(s.fd, &rfds); if (s.fd > maxfd) maxfd = s.fd; }
        if (stdin_open) FD_SET(STDIN_FILENO, &rfds);

        if (select(maxfd + 1, &rfds, NULL, NULL, NULL) < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        if (FD_ISSET(sfd, &rfds)) {
            struct sockaddr_in ca;
            socklen_t cl = sizeof ca;
            int nfd = accept(sfd, (struct sockaddr *)&ca, &cl);
            if (nfd >= 0 && s.fd >= 0) {          /* strict 1-1 */
                printf("[Server] Reject %s:%d (busy)\n",
                       inet_ntoa(ca.sin_addr), ntohs(ca.sin_port));
                reply(nfd, "421 Service not available\n");
                close(nfd);
            } else if (nfd >= 0) {
                int one = 1;               /* no Nagle delay on replies / RETR tail */
                setsockopt(nfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
                s.fd = nfd;
                printf("[Server] Accept %s:%d\n", inet_ntoa(ca.sin_addr), ntohs(ca.sin_port));
                reply(s.fd, "220 Service ready\n");
            }
        }

        if (stdin_open && FD_ISSET(STDIN_FILENO, &rfds)) {   /* operator chat */
            int n = read_line(STDIN_FILENO, line, sizeof line);
            if (n <= 0) {
                stdin_open = 0;
            } else {
                strip(line);
                if (s.fd < 0)            printf("[Server] (no client connected)\n");
                else if (line[0] != '\0') reply(s.fd, "MSG %s\n", line);
            }
        }

        if (s.fd >= 0 && FD_ISSET(s.fd, &rfds)) {
            int n = read_line(s.fd, line, sizeof line);
            if (n <= 0)                          end_session(&s, "EOF");
            else if (process_cmd(&s, line) < 0) end_session(&s, "QUIT or transfer error");
        }
    }
    close(sfd);
    return 0;
}
