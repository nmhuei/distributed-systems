# Distributed Systems (USTH)

Source code for Practical Works 1–7:

- `practice/`: PW1 — TCP file transfer (C)
- `rpc/`: PW2 — gRPC file transfer (C++17, Protocol Buffers)
- `MPI/`: PW3 — MPI file transfer (C++17, Open MPI)
- `WordCount/`: PW4 — MapReduce Word Count (C++17)
- `LongestPath/`: PW5 — MapReduce Longest Path (C++17)
- `GlusterFS/`: PW6 — GlusterFS distributed-replicated filesystem (Docker lab & benchmarks)
- `Sudoku/`: PW7 — Sudoku web game for Google App Engine (Python 3.12, Flask, Cloud Datastore)

## PW1 — TCP (`practice/`)

```bash
cd practice
make
./server            # terminal 1
./client            # terminal 2
```

## PW2 — RPC (`rpc/`)

```bash
cd rpc
make
./server            # terminal 1 (add -d for debug output)
./client upload <file>
./client download <filename>
```

`RPC_ADDRESS` overrides the default endpoint (`127.0.0.1:50051`).

## PW3 — MPI (`MPI/`)

```bash
cd MPI
make
mpirun -np 2 ./transfer [-d] upload <file>
mpirun -np 2 ./transfer [-d] download <filename>
```

## PW4 — Word Count (`WordCount/`)

```bash
cd WordCount
make
./wordcount [-d] [-j workers] <file> [file ...]
```

## PW5 — Longest Path (`LongestPath/`)

```bash
cd LongestPath
make
./longestpath [-d] [-j workers] <file> [file ...]
```

## PW6 — GlusterFS (`GlusterFS/`)

```bash
docker build -t gluster-lab GlusterFS/
bash GlusterFS/run_lab.sh up
bash GlusterFS/run_lab.sh bench
bash GlusterFS/run_lab.sh down
```

## PW7 — GAE Sudoku (`Sudoku/`)

```bash
cd Sudoku
python3 main.py                    # local server on http://127.0.0.1:8080
gcloud app deploy app.yaml index.yaml
```
