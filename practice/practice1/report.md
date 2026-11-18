# Practical Work 1: TCP File Transfer

### 1. Tổng quan

Mục tiêu: truyền file 1–1 qua TCP trên dòng lệnh, xây trên hệ thống chat có sẵn. Giữ nguyên mô hình chat và thêm:

- lệnh và mã phản hồi theo FTP (RFC 959): `USER`, `PASS`, `STOR`, `RETR`, `NLST`, `QUIT`; chat có tiền tố `MSG`;
- cách đóng khung để byte của file đi chung kết nối với lệnh (mục 2);
- 1–1 nghiêm ngặt: client thứ hai nhận `421`;
- chế độ debug `./server -d`: in mọi dòng giao thức.

Viết bằng C, POSIX socket API.

### 2. Thiết kế giao thức

FTP dùng hai kết nối; ở đây chỉ có một, nên lệnh và dữ liệu phải **ghép kênh**. TCP là luồng byte, không có ranh giới thông điệp, nên cần hai quy tắc:

1. **Lệnh là một dòng text kết thúc bằng `\n`**, ví dụ `STOR photo.jpg 4749\n`. Phản hồi bắt đầu bằng mã 3 chữ số.
2. **File là đúng *size* byte thô, *size* được báo trước**: trong lệnh `STOR`, hoặc trong phản hồi `150` của `RETR`. Bên nhận đếm byte, không tìm ký tự kết thúc.

Không dùng được ký tự phân cách, vì file nhị phân chứa mọi giá trị byte, kể cả `0x0a`. Base64 thì làm dữ liệu tăng 33%. Báo trước độ dài chỉ tốn vài byte.

**Hình 1: Trao đổi khi truyền một file 4.749 byte** (màu xanh lá: byte file thô)

![Hình 1: STOR và RETR](images/protocol.svg)

**Bảng 1: Thông điệp**

| Client gửi | Server trả lời | Ghi chú |
| :--- | :--- | :--- |
| *(connect)* | `220` / `421` | `421`: đang có client khác |
| `USER` *name* | `331` | |
| `PASS` *password* | `230` / `530` / `503` | `503`: chưa gửi `USER` |
| `STOR` *name size* | `150`, dữ liệu, `226` | trước `150`: `530`, `553`, `550`; ghi đĩa lỗi: `451` |
| `RETR` *name* | `150` *size*, dữ liệu, `226` | `530`, `553`, `550` |
| `NLST` | `150` *size*, danh sách, `226` | |
| `MSG` *text* | *(không)* | chat, hai chiều |
| `QUIT` | `221` | |
| *(lệnh lạ / thiếu tham số)* | `500` / `501` | |

Ba quyết định giữ cho luồng byte không bị lệch:

- **Lỗi báo trước `150`.** Nếu `150` đi trước rồi mới báo lỗi, client đã gửi byte file và server sẽ đọc chúng như lệnh.
- **Chat có tiền tố `MSG`**, nên không bị nhầm là phản hồi. Server chạy một luồng, nên chat không chen vào giữa dữ liệu file.
- **Phải đăng nhập** mới được truyền file (`530`); **tên file không chứa `/`** (`553`), nên `../server.c` không thoát được khỏi thư mục server.

Bên nhận vì vậy luôn ở một trong hai trạng thái: đọc dòng hoặc đếm byte (Hình 2).

**Hình 2: Máy trạng thái của một kết nối**

![Hình 2: READ_CMD / READ_DATA](images/states.svg)

### 3. Tổ chức hệ thống

Hai tiến trình, một kết nối TCP (Hình 3). File đi `samples/` → `server_files/` (sau `STOR`) → `received/` (sau `RETR`). Mỗi bên chạy một luồng quanh `select()`; file được đọc/ghi theo khối 4 KiB nên bộ nhớ không tăng theo kích thước file.

**Hình 3: Kiến trúc hệ thống**

![Hình 3: kiến trúc](images/architecture.svg)

Chương trình đi theo vòng đời socket trong slide (Hình 4, gốc từ Bryant & O'Hallaron, *CS:APP*); mục 4 đi lần lượt từng ô.

**Hình 4: Vòng đời socket client–server**

![Hình 4: Connection Lifecycle](images/lifecycle.svg)

Server chờ trên ba descriptor (Hình 5): socket lắng nghe, socket của client (`cfd` trong hình, `s.fd` trong code) và bàn phím (chat). Socket lắng nghe luôn được theo dõi, kể cả khi đã có client; nhờ vậy mới từ chối được client thứ hai (mục 4.4).

**Hình 5: Vòng lặp sự kiện của server**

![Hình 5: select() event loop](images/select.svg)

---

### 4. Cài đặt: theo vòng đời socket

| Bước | Client | Server | Mục |
| :---: | :--- | :--- | :---: |
| 1 | `socket` | `socket` | 4.1 |
| 2 | | `bind`, `listen` | 4.2 |
| 3 | `connect` | (kernel tự bắt tay) | 4.3 |
| 4 | đọc `220` / `421` | `accept` | 4.4 |
| 5 | `write` ↔ `read` | `read` ↔ `write` | 4.5 |
| 6 | `close` | `close`, quay lại `accept` | 4.6 |

#### 4.1. Bước 1: `socket()` ở cả hai phía

Server (`server.c:241–247`):

```c
    signal(SIGPIPE, SIG_IGN);
    mkdir(SERVER_DIR, 0755);

    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) { perror("socket"); return 1; }
    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);
```

Client (`client.c:213–214`):

```c
    g_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (g_sock < 0) { perror("socket"); return 1; }
```

- `socket(AF_INET, SOCK_STREAM, 0)`: tạo socket TCP/IPv4, trả về một file descriptor. Lúc này socket chưa có địa chỉ, chưa nối với ai.
- `SO_REUSEADDR`: chạy lại server ngay được, không phải chờ cổng hết `TIME_WAIT`.
- `SIGPIPE` bị bỏ qua: nếu bên kia đóng kết nối giữa lúc đang gửi, `send()` chỉ trả lỗi thay vì giết tiến trình.

#### 4.2. Bước 2: server `bind()` và `listen()`

Server (`server.c:249–256`):

```c
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sfd, (struct sockaddr *)&addr, sizeof addr) < 0) { perror("bind"); return 1; }
    if (listen(sfd, 5) < 0) { perror("listen"); return 1; }
    printf("[Server] Listening on port %d\n", port);
```

- `htons`/`htonl`: đổi sang thứ tự byte của mạng (big-endian). Không đổi thì trên máy x86, cổng 2121 (`0x0849`) bị hiểu thành 18696 (`0x4908`).
- `bind`: gắn socket với cổng 2121 trên mọi interface (`INADDR_ANY`).
- `listen(sfd, 5)`: từ đây kernel tự bắt tay TCP với client và giữ tối đa 5 kết nối chờ `accept()`.

Bước 1 + 2 chính là khối `open_listenfd` trên Hình 4.

#### 4.3. Bước 3: client `connect()`

Client (`client.c:210–229`):

```c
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
```

- `gethostbyname`: kết nối bằng tên máy, không ghi cứng IP.
- `TCP_NODELAY`: tắt thuật toán Nagle (lý do ở mục 5.3).
- `connect`: bắt tay 3 bước (mũi tên *Connection request*). Server **không cần đã gọi `accept()`**: kernel của server bắt tay thay nó, kết nối nằm trong hàng đợi của `listen` cho đến khi được lấy ra.

Bước 1 + 3 chính là khối `open_clientfd`.

#### 4.4. Bước 4: server `accept()`

`accept()` chặn chương trình; trong lúc đó server không đọc được lệnh hay bàn phím. Vì vậy server chờ bằng `select()` và chỉ `accept()` khi biết chắc có kết nối đang đợi.

Server (`server.c:264–294`):

```c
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
```

- Tập descriptor được dựng lại mỗi vòng, vì `select()` ghi đè lên nó; `sfd` luôn có mặt (dòng 267).
- `accept()` trả về **một socket mới** cho client đó; `sfd` vẫn tiếp tục lắng nghe.
- Đã có client thì gửi `421` rồi đóng (dòng 282–286). Phải `accept` rồi mới từ chối: nếu bỏ mặc, kernel vẫn bắt tay và client thứ hai sẽ chờ mãi.

Client đọc dòng đầu tiên (`client.c:232–236`): `220` thì vào phiên, `421` thì thoát.

#### 4.5. Bước 5: phiên `write` ↔ `read`

Vùng màu vàng của Hình 4: client gửi một lệnh, server đọc và trả lời, client đọc phản hồi.

##### 4.5.1. Gửi: `send_all()`

Client đổi dòng người dùng gõ thành dòng giao thức (`handle_input`, `client.c:178–202`): `/stor` thành `STOR`, text thường thành `MSG`, v.v. Mọi lần gửi ở cả hai phía đều qua `send_all()` (`server.c:35–48`):

```c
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
```

`send()` có thể gửi ít hơn số byte yêu cầu, nên phải lặp đến khi hết.

##### 4.5.2. Server đọc và trả lời

Khi socket client có dữ liệu (`server.c:307–311`):

```c
        if (s.fd >= 0 && FD_ISSET(s.fd, &rfds)) {
            int n = read_line(s.fd, line, sizeof line);
            if (n <= 0)                          end_session(&s, "EOF");
            else if (process_cmd(&s, line) < 0) end_session(&s, "QUIT or transfer error");
        }
```

`read_line()` (`server.c:68–83`):

```c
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
```

**Vì sao đọc từng byte:** đọc một khối lớn có thể lấy luôn những byte đầu của file đi ngay sau `STOR photo.jpg 4749\n`. Lệnh ngắn nên đọc từng byte tốn ít; dữ liệu file vẫn đọc theo khối 4 KiB.

`process_cmd()` (`server.c:189–228`) tách động từ, kiểm tra đăng nhập, rồi gọi `handle_stor`/`handle_retr`; `QUIT` trả `221` và báo đóng phiên. Mọi phản hồi đi qua `reply()`. Với `-d`, server in mọi dòng nhận/gửi (`[C->S]`, `[S->C]`) và vài byte đầu của khối dữ liệu đầu/cuối.

##### 4.5.3. Client đọc phản hồi

`wait_reply()` (`client.c:71–84`):

```c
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
```

Dòng `MSG` đến xen giữa được in ra rồi bỏ qua; hàm trả về mã đầu tiên gặp được.

##### 4.5.4. Truyền file lên: `STOR`

Client (`do_stor`, `client.c:101–134`) mở file `"rb"`, gửi `STOR name size`, chờ `150`, rồi gửi từng khối 4 KiB. Server (`server.c:96–133`):

```c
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
```

- Mọi kiểm tra và `fopen` xảy ra **trước** `150`.
- `need = min(còn thiếu, 4096)`: không bao giờ đọc lấn sang lệnh kế tiếp.
- Đĩa lỗi thì vẫn đọc cho đủ rồi mới trả `451`, để luồng không lệch. Client mất kết nối giữa chừng thì file dở bị xóa.

##### 4.5.5. Truyền file về: `RETR`

Server (`server.c:135–162`):

```c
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
```

Client không biết trước kích thước, nên server báo nó trong dòng `150`. Kích thước gửi dạng số thập phân, nên không phụ thuộc thứ tự byte của máy. Client (`do_retr`, `client.c:136–161`) nhận đúng chừng đó byte bằng `recv_exact()` (`client.c:86–99`):

```c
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
```

#### 4.6. Bước 6: `close()`

Server (`server.c:230–235`):

```c
static void end_session(session_t *s, const char *why) {
    close(s->fd);
    printf("[Server] Session ended (%s)\n", why);
    memset(s, 0, sizeof *s);
    s->fd = -1;
}
```

Hai cách kết thúc một phiên:

- **`QUIT`**: server trả `221` rồi đóng; client đóng sau khi nhận `221`.
- **EOF** (mũi tên *EOF* trên Hình 4): client đóng mà không gửi `QUIT`; `read_line()` của server nhận `0`.

`s->fd = -1` xóa trạng thái phiên; vòng sau `select()` chỉ còn chờ `sfd`, tức là server quay lại `accept()`.

#### 4.7. Hạn chế

- **Một luồng**: trong lúc truyền file, server không làm gì khác; client thứ hai phải chờ hết lượt truyền mới nhận `421`.
- **Không có timeout**: client báo kích thước rồi ngừng gửi sẽ chặn server (`SO_RCVTIMEO` sẽ sửa được).
- **Không mã hóa**: mật khẩu và nội dung file đi dạng rõ; cần TLS.
- **Tài khoản cố định**: chỉ có `admin`/`123`, ghi cứng trong `server.c` (dòng 209); không có cơ sở dữ liệu người dùng.
- Không resume; file trùng tên bị ghi đè; tên file không có dấu cách; `NLST` tối đa 8 KiB.

#### 4.8. Tính năng nổi bật

Cốt lõi là cách đóng khung. `recv()` trả về đoạn byte có độ dài bất kỳ, nên nếu tìm ký tự kết thúc như khi chat, một byte `0x0a` trong file sẽ làm lệch mọi lệnh sau. Báo trước kích thước cho phép bên nhận chỉ cần đếm byte; vì vậy lỗi cũng phải báo trước `150`, lúc chưa có byte file nào được gửi.

Mạng không tin cậy (slide 21–22). TCP lo thứ tự và truyền lại gói mất, nhưng không xử lý hai trường hợp ở tầng ứng dụng: `send()` gửi thiếu khi buffer đầy, nên cần `send_all`; và kết nối đứt giữa chừng, khi đó server biết file chưa đủ nhờ kích thước báo trước nên xóa file dở. MD5 (Hình 7) kiểm tra từ đầu này đến đầu kia, bắt được cả lỗi của chương trình mà checksum TCP không thấy.

Độ trễ không bằng 0 (slide 23: 89 ms khứ hồi Hà Nội – Washington). Thời gian truyền file nhỏ phụ thuộc vào số vòng khứ hồi: `STOR` cần hai vòng, tức khoảng 180 ms trên đường đó. FTP chuẩn tốn thêm một lần bắt tay vì mở kết nối dữ liệu riêng cho mỗi file; ở đây file đi trên kết nối sẵn có. `TCP_NODELAY` bỏ thêm 40 ms chờ do Nagle (mục 5.3).

Băng thông có hạn (slide 24): Base64 biến 3 byte thành 4, tức thêm 341 KiB cho file 1 MiB; gửi byte thô tránh được phần này. Bài làm chưa nén dữ liệu.

Máy hai đầu có thể khác nhau (slide 26, 28). Client tìm server bằng tên máy (`gethostbyname`), không bằng IP cố định. Số nguyên gửi dạng nhị phân sẽ sai nếu hai máy khác thứ tự byte hoặc khác độ dài `long`, nên cổng đi qua `htons` và kích thước file được gửi dạng số thập phân.

Khó tìm lỗi (slide 27): `./server -d` in từng dòng giao thức theo thứ tự, nên nhìn log là biết phiên dừng ở bước nào.
---

### 5. Đánh giá

Chạy trên một máy qua loopback, server bật `-d`. File thử: `photo.jpg` (JPEG, 4.749 byte) và `big.bin` (1 MiB ngẫu nhiên).

#### 5.1. Một phiên làm việc

Hình 6 đóng khung từng bước, cùng màu ở hai bên: khung 0–1 là bước 1–4 (kết nối và `220`), khung 2–8 là bước 5, khung 10 là bước 6 (`QUIT`). Khung 9 là một client thứ hai, bị từ chối ở bước 4 của nó. Trong đó:

- **Khung 4**: `ff d8 ff e0 … 4a 46` (khung vàng) là header JPEG, tức file đi dạng byte thô; đủ 4.096 + 653 = 4.749 byte thì server trả `226`.
- **Khung 6**: `RETR` nhận kích thước trong dòng `150 4749`.
- **Khung 9**: client B bị trả `421`, phiên của A không bị ảnh hưởng.

Thời gian in trong hình chỉ là một lần chạy, khi server đang in log; số đo hiệu năng ở mục 5.3.

**Hình 6: Server bật debug (trái) và client A (phải)**

![Hình 6: phiên làm việc](screenshots/1-session.png)

#### 5.2. Toàn vẹn dữ liệu

File gốc (`samples/`), file server nhận (`server_files/`) và file client tải về (`received/`) có cùng MD5: không byte nào sai lệch sau hai lần truyền.

**Hình 7: MD5 của file gốc, file đã gửi và file nhận về**

![Hình 7: MD5](screenshots/2-md5.png)

#### 5.3. Hiệu năng: vì sao cần `TCP_NODELAY`

Khi để mặc định (Nagle bật), mỗi file nhỏ chậm thêm khoảng 40 ms. Khối cuối của file thường nhỏ (653 byte với `photo.jpg`); Nagle (RFC 896) giữ nó lại chờ ACK, còn server lại trì hoãn ACK (RFC 1122) vì chưa có gì để gửi kèm. Hai bên chờ nhau đến khi bộ đếm delayed ACK hết hạn. Vì vậy cả hai phía đều bật `TCP_NODELAY`.

Cách đo: client tính thời gian từ lúc nhận `150` đến lúc nhận `226`, tức chỉ phần truyền dữ liệu, không tính vòng khứ hồi của lệnh; 30 lần mỗi trường hợp, server không bật `-d`; cột "Nagle bật" là cùng mã nguồn, bỏ hai lệnh `setsockopt(TCP_NODELAY)`. Đơn vị ms, median / max:

| File | Chiều | Nagle bật | `TCP_NODELAY` |
| :--- | :--- | ---: | ---: |
| `photo.jpg` | upload | 43,59 / 47,68 | 0,091 / 0,331 |
| `photo.jpg` | download | 43,63 / 48,01 | 0,027 / 0,093 |
| `big.bin` | upload | 1,17 / 44,50 | 2,13 / 3,76 |
| `big.bin` | download | 0,77 / 42,29 | 1,80 / 3,62 |

Với `photo.jpg`, median giảm từ khoảng 43 ms xuống dưới 0,1 ms. Với `big.bin`, median tăng khoảng 1 ms vì mỗi khối 4 KiB thành một segment riêng, nhưng thời gian tối đa giảm từ 44 ms xuống dưới 4 ms. Số đo trên loopback chỉ dùng để so sánh hai cấu hình, không phản ánh mạng thật.

---

### 6. Tác giả và mã nguồn

Tác giả: **nmhuei**

GitHub: <https://github.com/nmhuei/distributed-systems/tree/main/practice>
