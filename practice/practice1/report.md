# Practical Work 1: TCP File Transfer

> Bản tiếng Việt của báo cáo `01.tcp.file.transfer.tex`. Các đoạn code trích nguyên văn từ `server.c` và `client.c`, kèm số dòng.

---

### 1. Tổng quan

Mục tiêu (slide 49): truyền file 1–1 qua TCP/IP trên dòng lệnh, xây trên hệ thống chat có sẵn, gồm một server và một client dùng socket.

Hệ thống chat gốc là chat 1–1 trên một kết nối TCP: mỗi bên gõ một dòng là gửi đi một dòng. Bài làm giữ nguyên mô hình đó và thêm:

- **lệnh và mã phản hồi theo FTP** (RFC 959): `USER`/`PASS`, `STOR` (upload), `RETR` (download), `NLST` (liệt kê), `QUIT`; dòng chat được gắn tiền tố `MSG` để không lẫn với lệnh;
- **cách đóng khung dữ liệu file** để byte của file đi chung kết nối với lệnh và chat (mục 2);
- **quy tắc 1–1 nghiêm ngặt**: khi đã có một client, client thứ hai nhận `421` và bị đóng;
- **chế độ debug** `./server -d`: server in ra mọi dòng giao thức, dùng cho các hình ở mục 5.

Cả hai chương trình viết bằng C với POSIX socket API.

### 2. Thiết kế giao thức

FTP dùng hai kết nối TCP (lệnh và dữ liệu). Hệ thống giữ một kết nối duy nhất như chương trình chat và **ghép kênh** trên đó. Khó khăn: TCP là luồng byte, không có ranh giới thông điệp, nên bên nhận cần quy tắc để biết lệnh kết thúc ở đâu và file kết thúc ở đâu. Hai quy tắc:

1. **Dòng điều khiển là text kết thúc bằng `\n`** (byte `0x0a`): động từ + tham số cách nhau bởi dấu cách, ví dụ `STOR photo.jpg 4749\n`. Phản hồi bắt đầu bằng mã 3 chữ số.
2. **Dữ liệu file là đúng *size* byte thô, và *size* được báo trước.** Với `STOR`, client ghi size trong lệnh; với `RETR`, server ghi size trong phản hồi `150`. Bên nhận **đếm byte**, không bao giờ tìm ký tự kết thúc.

Không thể dùng ký tự phân cách cho file: dữ liệu nhị phân chứa mọi giá trị byte, kể cả `0x0a` và `0x00` (file thử 1 MiB ngẫu nhiên chứa khoảng 4.000 byte mỗi loại). Escape hoặc Base64 giải quyết được nhưng tốn thêm (Base64 làm dữ liệu tăng 33%). Báo trước độ dài chỉ tốn vài byte mỗi file và giữ nguyên dữ liệu.

**Hình 1: Trao đổi khi truyền một file 4.749 byte** (cùng số byte như Hình 6; màu xanh lá là byte file thô)

![Hình 1: STOR và RETR](images/protocol.svg)

**Bảng 1: Thông điệp**

| Client gửi | Server trả lời | Ghi chú |
| :--- | :--- | :--- |
| *(connect)* | `220` / `421` | `421`: đang có client khác |
| `USER` *name* | `331` | |
| `PASS` *password* | `230` / `530` / `503` | `503` nếu chưa gửi `USER` |
| `STOR` *name size* | `150`, *size* byte từ client, `226` | trước `150`: `530`, `553`, `550`; sau khi nhận đủ: `451` nếu ghi đĩa lỗi |
| `RETR` *name* | `150` *size*, *size* byte, `226` | `530`, `553`, `550` |
| `NLST` | `150` *size*, danh sách, `226` | cùng cách đóng khung như `RETR` |
| `MSG` *text* | *không trả lời* | chat; server cũng gửi `MSG` |
| `QUIT` | `221` | server đóng kết nối |
| *(lệnh khác / thiếu tham số)* | `500` / `501` | |

Ba quyết định giữ cho luồng byte không bị lệch:

- **Lỗi được báo trước `150`.** Server mở file trước, nếu không được thì trả `550`. Nếu `150` đi trước, client đã bắt đầu gửi byte file trong khi server lại đọc chúng như lệnh.
- **Chat có tiền tố `MSG`**, nên một dòng chat đến lúc client đang chờ phản hồi sẽ được in ra rồi bỏ qua, không bị nhầm là phản hồi. Server xử lý tuần tự trên một luồng, nên chat không bao giờ chen vào giữa các byte của một file.
- **Bắt buộc đăng nhập** cho lệnh file (`530`), và **tên file phải là tên trơn** (`553`): không có `/`, nên `../server.c` không thoát được khỏi thư mục của server.

Hai quy tắc đóng khung khiến bên nhận luôn ở một trong hai trạng thái: đọc dòng hoặc đếm byte (Hình 2). Server dùng chúng khi `STOR`, client dùng khi `RETR`.

**Hình 2: Máy trạng thái đọc một kết nối**

![Hình 2: READ_CMD / READ_DATA](images/states.svg)

### 3. Tổ chức hệ thống

Hệ thống gồm hai tiến trình nối với nhau bằng một kết nối TCP (Hình 3). File đi theo đường `samples/` (client) → `server_files/` (server, sau `STOR`) → `received/` (client, sau `RETR`). Mỗi tiến trình chạy một luồng duy nhất quanh `select()`: client chờ đồng thời bàn phím và socket, nên tin chat từ server hiện ra ngay cả khi người dùng không gõ. File được đọc/ghi theo khối 4 KiB, nên bộ nhớ dùng không tăng theo kích thước file.

**Hình 3: Kiến trúc hệ thống**

![Hình 3: kiến trúc](images/architecture.svg)

Bên trong, chương trình đi theo vòng đời socket client–server trong slide môn học (Hình 4; sơ đồ gốc từ Bryant & O'Hallaron, *Computer Systems: A Programmer's Perspective*). Mục 4 đi lần lượt từng ô của sơ đồ này.

**Hình 4: Vòng đời socket của một phiên client–server**

![Hình 4: Connection Lifecycle](images/lifecycle.svg)

Server chờ trên ba descriptor (Hình 5): socket lắng nghe, socket của client đang kết nối (`cfd` trong hình, `s.fd` trong code), và bàn phím của người vận hành để chat. Socket lắng nghe luôn nằm trong tập theo dõi, kể cả khi đã có client; đó là cách quy tắc 1–1 hoạt động (mục 4.4).

**Hình 5: Vòng lặp sự kiện của server**

![Hình 5: select() event loop](images/select.svg)

---

### 4. Cài đặt: đi theo vòng đời socket

Mục này đi lần lượt các ô của Hình 4, từ trên xuống. Mỗi bước có đoạn code then chốt của phía đang làm việc, kèm giải thích các hàm theo thứ tự được gọi.

| Bước | Client | Server | Mục |
| :---: | :--- | :--- | :---: |
| 1 | `socket` | `socket` | 4.1 |
| 2 | | `bind`, `listen` | 4.2 |
| 3 | `connect` (*Connection request*) | (kernel tự bắt tay) | 4.3 |
| 4 | đọc lời chào `220` / `421` | `accept` | 4.4 |
| 5 | `write` ↔ `read` | `read` ↔ `write` | 4.5 |
| 6 | `close` | `close`, quay lại `accept` | 4.6 |

#### 4.1. Bước 1: Cả hai phía tạo socket, `socket()`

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

1. `socket(AF_INET, SOCK_STREAM, 0)` (cả hai phía): tạo một đầu cuối giao tiếp IPv4 (`AF_INET`) kiểu luồng byte tin cậy, đúng thứ tự (`SOCK_STREAM`, tức TCP). Hàm trả về một file descriptor (`sfd`, `g_sock`); lúc này socket **chưa có địa chỉ và chưa nối với ai**.
2. `setsockopt(SO_REUSEADDR)` (server): cho phép `bind` lại cổng 2121 ngay sau khi server tắt, không phải chờ trạng thái `TIME_WAIT` (khoảng một phút).
3. `signal(SIGPIPE, SIG_IGN)` (server; client ở dòng 208): nếu bên kia đóng kết nối đúng lúc mình đang gửi, kernel phát `SIGPIPE`, mặc định sẽ giết tiến trình. Bỏ qua tín hiệu này thì `send()` chỉ trả lỗi và chương trình tự xử lý. `mkdir` tạo thư mục `server_files/`.

#### 4.2. Bước 2: Server gắn địa chỉ và lắng nghe, `bind()` và `listen()`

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

1. `htons(port)`, `htonl(INADDR_ANY)`: đổi số sang **thứ tự byte của mạng** (big-endian). Máy x86 dùng little-endian; nếu quên bước này, cổng 2121 (`0x0849`) sẽ bị hiểu thành 18696 (`0x4908`). `INADDR_ANY` (`0.0.0.0`) nghĩa là nhận kết nối trên mọi interface.
2. `bind()`: gắn socket với `0.0.0.0:2121` để client biết tìm server ở đâu. Nếu cổng đang bị một tiến trình khác giữ, `perror` in `bind: Address already in use`.
3. `listen(sfd, 5)`: chuyển socket sang chế độ **thụ động**. Từ đây kernel tự trả lời bắt tay TCP và giữ tối đa 5 kết nối đã bắt tay xong trong một hàng đợi, chờ chương trình gọi `accept()`.

Bước 1 và 2 phía server chính là khối `open_listenfd` trên Hình 4.

#### 4.3. Bước 3: Client kết nối tới server, `connect()`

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

1. `gethostbyname(host)`: đổi tên máy (`localhost` hoặc tên một máy trong mạng) thành địa chỉ IP qua `/etc/hosts` hoặc DNS, nên không phải ghi cứng IP trong chương trình.
2. `memcpy(… h_addr_list[0] …)`: chép địa chỉ IP vừa tìm được. Địa chỉ này đã ở thứ tự byte của mạng nên chép nguyên; chỉ cổng cần `htons`.
3. `setsockopt(IPPROTO_TCP, TCP_NODELAY)`: tắt thuật toán Nagle; lý do ở mục 5.3.
4. `connect()`: mũi tên nét đứt *Connection request*. Kernel gửi SYN, nhận SYN-ACK, gửi ACK (bắt tay 3 bước), rồi `connect` trả về khi kết nối đã thiết lập. Server **chưa cần gọi `accept()`**: nhờ `listen()`, kernel phía server đã tự bắt tay và để kết nối nằm trong hàng đợi cho đến khi chương trình lấy ra.

Bước 1 và 3 phía client chính là khối `open_clientfd` trên Hình 4.

#### 4.4. Bước 4: Server chấp nhận kết nối, `accept()`

`accept()` chặn chương trình cho đến khi có client, và trong lúc chặn server không đọc được lệnh của client hiện tại hay bàn phím. Vì vậy server chờ trên nhiều descriptor bằng `select()` và chỉ gọi `accept()` khi chắc chắn có kết nối đang đợi.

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

1. `FD_ZERO`, `FD_SET`: dựng tập descriptor cần theo dõi, làm lại ở **mỗi vòng** vì `select()` ghi đè lên tập. `sfd` luôn có mặt (dòng 267), kể cả khi đã có client.
2. `select()`: tiến trình ngủ trong kernel cho đến khi có descriptor đọc được, nên không tốn CPU khi rảnh. `sfd` đọc được nghĩa là hàng đợi của `listen` có một kết nối đã bắt tay xong.
3. `accept()`: lấy kết nối đó ra và trả về **một descriptor mới** `nfd` riêng cho client này. `sfd` vẫn tiếp tục lắng nghe; từ đây server có một socket để nghe và một socket để nói chuyện.
4. Quy tắc 1–1 (dòng 282–286): nếu đã có client, server gửi `421` qua `nfd` rồi `close(nfd)`. Client thứ hai nhận câu trả lời rõ ràng; nếu server không `accept`, kernel vẫn bắt tay và client đó sẽ chờ mãi.
5. Nếu đang rảnh: bật `TCP_NODELAY` cho socket mới (cùng lý do như client), lưu `s.fd = nfd`, gửi `220 Service ready`.

Phía client, lần đọc đầu tiên là lời chào (`client.c:232–236`): nhận `220` thì vào phiên làm việc, nhận `421` thì đóng socket và thoát.

#### 4.5. Bước 5: Phiên client/server, vòng `write` ↔ `read`

Đây là vùng màu vàng của Hình 4: client gửi một dòng lệnh, server đọc và trả lời, client đọc phản hồi; lặp lại cho đến khi đóng. Trong code, `write`/`read` của sơ đồ là `send()` và `recv()`/`read()`.

##### 4.5.1. Gửi: `send_all()`

Client chuyển dòng người dùng gõ thành dòng giao thức trong `handle_input()` (`client.c:178–202`): dòng không bắt đầu bằng `/` thành `MSG <text>`; `/user`, `/pass`, `/stor`, `/retr`, `/list`, `/quit` gọi hàm tương ứng. Mọi lần gửi, ở cả hai phía, đều qua `send_all()` (`server.c:35–48`; client có bản giống hệt):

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

1. `send()` chỉ đưa dữ liệu vào buffer gửi của kernel và có thể nhận **ít hơn `len` byte**. Hàm dịch con trỏ và lặp đến khi gửi hết.
2. `MSG_NOSIGNAL`: nếu bên kia đã đóng, `send` trả lỗi thay vì phát `SIGPIPE`.

##### 4.5.2. Server đọc và trả lời

Khi socket client đọc được (`server.c:307–311`):

```c
        if (s.fd >= 0 && FD_ISSET(s.fd, &rfds)) {
            int n = read_line(s.fd, line, sizeof line);
            if (n <= 0)                          end_session(&s, "EOF");
            else if (process_cmd(&s, line) < 0) end_session(&s, "QUIT or transfer error");
        }
```

Một dòng được đọc bằng `read_line()` (`server.c:68–83`; client có bản giống hệt):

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

1. `read(fd, &c, 1)`: đọc **đúng một byte** mỗi lần và dừng ở `\n`. Một lần đọc khối lớn có thể trả về nửa lệnh, hoặc lệnh kèm luôn những byte đầu của file đi sau `STOR photo.jpg 4749\n`. Lệnh thì ngắn nên đọc từng byte tốn ít; dữ liệu file được đọc theo khối 4 KiB. Dùng `read()` thay vì `recv()` để cùng một hàm đọc được cả socket lẫn bàn phím.
2. Hàm trả `0` khi bên kia đã đóng (EOF), dùng ở bước 6.

Dòng đọc được chuyển cho `process_cmd()` (`server.c:188–228`): hàm bỏ `\r\n` ở cuối; dòng `MSG` chỉ được in ra, không trả lời; `USER`/`PASS` kiểm tra tài khoản `admin`/`123` (trạng thái đăng nhập nằm trong `session_t`); `STOR`/`RETR` tách tên và kích thước bằng `sscanf("%255s %lld")`, trong đó `%255s` giới hạn độ dài tên đúng bằng buffer, rồi gọi `handle_stor`/`handle_retr`; `QUIT` trả `221` rồi báo đóng phiên; lệnh lạ trả `500`.

Mọi phản hồi đi qua `reply()` (`server.c:50–58`), hàm định dạng dòng bằng `vsnprintf` rồi gửi bằng `send_all`. Ở chế độ debug (`-d`), `reply()` in mọi dòng gửi đi dạng `[S->C] …`, `process_cmd()` in mọi dòng nhận được dạng `[C->S] …`, và `debug_data()` in kích thước cùng 8 byte đầu (hex) của khối đầu và khối cuối mỗi file. Khi người vận hành gõ một dòng, server gửi nó cho client dạng `MSG <text>` (`server.c:296–305`).

##### 4.5.3. Client đọc phản hồi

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

`wait_reply()` (`client.c:71–84`) đọc từng dòng cho đến khi gặp một phản hồi có mã: dòng `MSG` là chat đến xen giữa nên được in ra rồi bỏ qua; mã 3 chữ số (`150`, `226`, `421`, …) được trả về để hàm gọi quyết định bước tiếp. Ngoài lúc chờ phản hồi, vòng `select()` của client (`client.c:238–262`) in các dòng chat đến bất kỳ lúc nào và chuyển dòng người dùng gõ cho `handle_input()`.

##### 4.5.4. Một vòng có file: `STOR`

Client (`do_stor`, `client.c:101–134`) lấy kích thước file bằng `stat`, mở file ở chế độ nhị phân `"rb"` **trước** khi gửi lệnh, gửi `STOR name size`, và chỉ khi nhận `150` mới gửi dữ liệu: `fread` từng khối 4 KiB rồi `send_all` đúng `n` byte vừa đọc (không dùng `strlen`, vì file có byte `0x00`), cuối cùng chờ `226`. Phía server (`server.c:96–133`):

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

1. Kiểm tra đăng nhập (`530`) và tên file (`553`, mục 2), rồi `fopen(path, "wb")`. Mở thất bại thì trả `550` **trước** `150`, lúc client chưa gửi byte nào.
2. Sau `150`, server ở trạng thái `READ_DATA` (Hình 2): `recv` với `need = min(còn thiếu, 4096)` nên không bao giờ đọc lấn sang lệnh kế tiếp; `fwrite` ghi đúng `n` byte vừa nhận.
3. Nếu đĩa lỗi, server vẫn đọc tiếp cho đủ *size* rồi mới trả `451`, để luồng byte không lệch.
4. Nếu client mất kết nối giữa chừng (`recv` trả 0 trước khi đủ), file dở dang bị xóa và phiên bị đóng.

##### 4.5.5. Một vòng có file: `RETR`

Phía server (`server.c:135–162`):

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

1. `fopen` rồi `fstat(fileno(fp))`: lấy kích thước của **chính file đã mở**; file không tồn tại hoặc là thư mục thì trả `550`.
2. `150 <size>`: client không biết trước kích thước nên server báo nó trong dòng `150`. Kích thước gửi dạng số thập phân, nên không phụ thuộc thứ tự byte của máy.
3. `fread` → `send_all` từng khối 4 KiB đến hết file, rồi `226`.

Phía client (`do_retr`, `client.c:136–161`) đọc kích thước sau `"150 "` bằng `atoll`, mở `received/<tên>` ở chế độ `"wb"`, rồi nhận đúng chừng đó byte bằng `recv_exact()` (`client.c:86–99`):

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

Đây là bản đối xứng của vòng nhận trong `handle_stor`: không đọc quá kích thước đã báo, và trả về số byte thực nhận để hàm gọi biết kết nối có bị mất giữa chừng hay không. `NLST` cũng dùng hàm này, ghi ra màn hình thay vì vào file.

#### 4.6. Bước 6: Đóng kết nối, `close()`

Server (`server.c:230–235`):

```c
static void end_session(session_t *s, const char *why) {
    close(s->fd);
    printf("[Server] Session ended (%s)\n", why);
    memset(s, 0, sizeof *s);
    s->fd = -1;
}
```

Có hai đường dẫn tới `end_session()`, cả hai từ nhánh đọc socket ở 4.5.2:

- **Đường bình thường, `QUIT`**: client gõ `/quit`, gửi `QUIT`; server trả `221` và `process_cmd` báo đóng phiên (dòng 310). Client nhận `221` rồi gọi `close(g_sock)` (`client.c:263`).
- **Đường EOF** (mũi tên *EOF* trên Hình 4): client đóng socket mà không gửi `QUIT`, chẳng hạn khi bị tắt đột ngột. Kernel phía client gửi FIN, `read_line()` của server nhận `0`, và server gọi `end_session(&s, "EOF")` (dòng 309).

Trong `end_session()`, `close(s->fd)` đóng socket của client này; `memset` và `s->fd = -1` xóa trạng thái đăng nhập. Ở vòng sau, `select()` chỉ còn chờ trên `sfd`, tức là server **quay lại `accept()`** cho client tiếp theo (mũi tên từ `close` về `accept` trên Hình 4). Bản thân `sfd` chỉ đóng khi server dừng hẳn.

#### 4.7. Hạn chế

- **Một luồng**: trong lúc truyền một file, server không phục vụ việc gì khác. Client thứ hai kết nối lúc đó phải chờ hết lượt truyền mới nhận `421`, và chat của người vận hành cũng phải chờ. (Đổi lại, nhờ vậy chat không bao giờ chen vào giữa dữ liệu file.)
- **Không có timeout nhận**: client báo kích thước rồi ngừng gửi sẽ chặn server; `SO_RCVTIMEO` sẽ sửa được.
- **Không mã hóa**: log debug che mật khẩu, nhưng trên đường truyền `PASS 123` và nội dung file đều ở dạng rõ, ai nghe lén cũng đọc được. Cần TLS.
- **Khác**: không có resume khi đứt kết nối; file trùng tên bị ghi đè không cảnh báo; tên file không được chứa dấu cách; danh sách `NLST` giới hạn 8 KB.

#### 4.8. Những điểm nổi bật

Phần lớn các điểm dưới đây cũng là cách bài làm tránh các sai lầm thường gặp về mạng trong slide 21–28.

| Điểm nổi bật | Mục | Tránh được sai lầm |
| :--- | :---: | :--- |
| Luồng byte không bao giờ lệch: đếm byte thay vì tìm ký tự kết thúc, lỗi luôn báo trước `150` | 2, 4.5.4 | |
| Không mất dữ liệu khi `send` gửi thiếu; client mất giữa chừng thì file dở bị xóa, server không bị `SIGPIPE` giết | 4.1, 4.5.1, 4.5.4 | mạng tin cậy |
| Không có độ trễ 40 ms ở file nhỏ nhờ `TCP_NODELAY` | 4.3, 5.3 | độ trễ bằng 0 |
| Gửi byte thô thay vì Base64; bộ nhớ cố định 4 KiB dù file lớn cỡ nào | 2, 4.5.4 | băng thông vô hạn |
| Kết nối bằng tên máy, không ghi cứng địa chỉ IP | 4.3 | topology không đổi |
| Số trên dây không phụ thuộc máy: `htons`/`htonl`, kích thước gửi dạng số thập phân | 4.2, 4.5.5 | mạng đồng nhất |
| Chế độ debug `-d`: thấy toàn bộ giao thức ngay trên terminal | 4.5.2, 5.1 | |

---

### 5. Đánh giá

Server và client chạy trên cùng một máy qua loopback, server ở chế độ debug (`-d`). Hai file thử: `photo.jpg` (ảnh JPEG 4.749 byte) và `big.bin` (1 MiB byte ngẫu nhiên).

#### 5.1. Một phiên làm việc

Trong Hình 6, mỗi bước được đóng khung cùng màu ở cả hai bên, đánh số theo thứ tự xảy ra: khung 0–1 là bước 1–4 của Hình 4 (tạo socket, `listen`, `connect`, `accept` rồi `220`), khung 2–9 là phiên làm việc (bước 5), khung 10 là bước 6 (`QUIT`, đường đóng bình thường). Ba điểm đáng chú ý:

- **Khung 4**: `ff d8 ff e0 … 4a 46` (khung vàng) là header JPEG. File đi dạng byte thô, không mã hóa: đúng 4.096 + 653 = 4.749 byte, rồi server mới trả `226`.
- **Khung 6**: với `RETR`, server báo kích thước ngay trong dòng `150 4749`, trước khi gửi dữ liệu.
- **Khung 9**: client B kết nối khi A đang làm việc; server `accept()` kết nối đó, trả `421` rồi đóng, còn phiên của A tiếp tục bình thường.

Thời gian in bên client chỉ là một lần chạy, khi server đang in log debug ra terminal; số liệu hiệu năng ở mục 5.3.

**Hình 6: Server ở chế độ debug (trái) và client A (phải), từng bước được đóng khung**

![Hình 6: phiên làm việc](screenshots/1-session.png)

#### 5.2. Toàn vẹn dữ liệu

Mỗi file tồn tại ở ba nơi: `samples/` là **file gốc** trên client, `server_files/` là **file đã gửi đi**, server lưu lại sau `STOR`, và `received/` là **file nhận về**, client tải lại sau `RETR`. Cả ba có cùng một MD5 (khung vàng): không byte nào bị mất hay bị đổi sau hai lần truyền.

**Hình 7: MD5 của file gốc, file đã gửi và file nhận về**

![Hình 7: MD5](screenshots/2-md5.png)

#### 5.3. Hiệu năng: vì sao cần `TCP_NODELAY`

Với cấu hình TCP mặc định (thuật toán Nagle bật), giao thức này chịu một độ trễ khoảng 40 ms ở mỗi file nhỏ. Khối cuối của một file thường nhỏ (với `photo.jpg` là 653 byte sau khối 4.096 byte). Nagle (RFC 896) giữ segment nhỏ lại cho đến khi dữ liệu trước đó được ACK, còn bên nhận trì hoãn ACK (delayed ACK, RFC 1122) vì chưa có gì để gửi kèm cho đến `226`. Hai bên chờ nhau đến khi bộ đếm delayed ACK hết hạn, khoảng 40 ms trên Linux. Bắt gói tin trên loopback xác nhận điều này: khối 653 byte rời client 40 ms sau khối đầu, ngay sau ACK của server. Vì vậy cả client lẫn server đều bật `TCP_NODELAY` (mục 4.3 và 4.4).

**Cách đo**: client đo thời gian từ khi nhận `150` đến khi nhận `226` bằng `clock_gettime(CLOCK_MONOTONIC)`. Mỗi trường hợp chạy 30 lần, server không bật `-d`. Cột "Nagle bật" dùng cùng mã nguồn nhưng bỏ hai lệnh `setsockopt(TCP_NODELAY)`. Đơn vị ms, median / max:

| File | Chiều | Nagle bật | `TCP_NODELAY` |
| :--- | :--- | ---: | ---: |
| `photo.jpg` | upload | 43,59 / 47,68 | 0,091 / 0,331 |
| `photo.jpg` | download | 43,63 / 48,01 | 0,027 / 0,093 |
| `big.bin` | upload | 1,17 / 44,50 | 2,13 / 3,76 |
| `big.bin` | download | 0,77 / 42,29 | 1,80 / 3,62 |

File nhỏ nhanh hơn hàng trăm lần. Với file 1 MiB, median chậm hơn khoảng 1 ms vì mỗi khối 4 KiB thành một segment riêng, nhưng trường hợp xấu nhất giảm từ 44 ms xuống dưới 4 ms. Đây là số đo trên loopback, không có độ trễ mạng thật, nên chỉ dùng để so sánh hai cấu hình; trên mạng LAN thời gian tuyệt đối sẽ lớn hơn.

---

### 6. Tác giả và mã nguồn

Bài làm cá nhân: *(họ tên, mã sinh viên)* thực hiện toàn bộ, từ thiết kế giao thức, viết server và client, đến kiểm thử, đo đạc và viết báo cáo.

Mã nguồn đầy đủ (server, client, Makefile, hình vẽ): <https://github.com/nmhuei/distributed-systems/tree/main/practice>

### Build và chạy

```bash
make                          # build ./server và ./client
./server [-d] [port]          # mặc định 2121; -d: in mọi dòng giao thức; gõ một dòng để chat với client
./client [host] [port]        # mặc định localhost 2121
  /user admin   /pass 123   /stor samples/photo.jpg   /list   /retr photo.jpg   /quit
```
