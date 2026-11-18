# Distributed Systems (USTH)

## Practical Work 1: TCP file transfer (`practice/`)

1–1 file transfer over a single TCP connection: chat, FTP-style commands and raw file
bytes share one socket. Reports: [`01.tcp.file.transfer.pdf`](practice/practice1/01.tcp.file.transfer.pdf) (English, LaTeX) and [`report.md`](practice/practice1/report.md) (Vietnamese).

### Build

```bash
cd practice
make            # builds ./server and ./client
```

### Run

```bash
./server [-d] [port]        # default port 2121; -d prints every protocol line
./client [host] [port]      # default localhost 2121
```

Type a line in the server terminal to chat with the connected client.

### Client commands

| Command | Action |
| :--- | :--- |
| `/user <name>`, `/pass <password>` | log in (test account: `admin` / `123`) |
| `/stor <path>` | upload a local file to `server_files/` |
| `/retr <name>` | download a file into `received/` |
| `/list` | list files on the server |
| `/quit` | close the session |
| any other text | chat message |

Test files are in `practice/samples/` (`photo.jpg`, `big.bin`).
