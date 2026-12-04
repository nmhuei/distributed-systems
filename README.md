# Distributed Systems (USTH)

Source code for Practical Works 1–5:

- `practice/`: PW1 — TCP file transfer (C)
- `rpc/`: PW2 — gRPC file transfer (C++17, Protocol Buffers)
- `MPI/`: PW3 — MPI file transfer (C++17, Open MPI)
- `WordCount/`: PW4 — MapReduce Word Count (C++17)
- `LongestPath/`: PW5 — MapReduce Longest Path (C++17)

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
