# Distributed Systems (USTH)

## Practical Work 1: TCP file transfer (`practice/`)

1–1 file transfer over a single TCP connection: chat, FTP-style commands
(`USER`, `PASS`, `STOR`, `RETR`, `NLST`, `QUIT`) and raw file bytes share one socket.
Report: [`practice/practice1/report.md`](practice/practice1/report.md).

```bash
cd practice
make
./server -d            # -d prints every protocol line
./client localhost     # then: /user admin  /pass 123  /stor samples/photo.jpg  /retr photo.jpg  /quit
```
