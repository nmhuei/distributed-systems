import concurrent.futures
import os
import shutil
import statistics
import subprocess
import sys
import threading
import time

MOUNT = "/mnt/gluster"
CLIENT_VOL = sys.argv[1]
SMALL_N = int(sys.argv[2])
LARGE_FILES = int(sys.argv[3])
LARGE_MB = int(sys.argv[4])
TRIALS = int(sys.argv[5])
USE_FSYNC = "--fsync" in sys.argv[6:]
THREADS = 4


def remount():
    if os.path.ismount(MOUNT):
        subprocess.run(["umount", MOUNT], check=True)
    subprocess.run(["mount", "-t", "glusterfs", f"gfs1:/{CLIENT_VOL}", MOUNT], check=True)


def warm_pool(ex, workers):
    barrier = threading.Barrier(workers)
    list(ex.map(lambda _: barrier.wait(), range(workers)))


def write_small_batch(root, count, fsync):
    payload = b"x" * 4096

    def task(i):
        p = os.path.join(root, f"f{i:04d}.dat")
        with open(p, "wb") as f:
            f.write(payload)
            if fsync:
                f.flush()
                os.fsync(f.fileno())

    with concurrent.futures.ThreadPoolExecutor(max_workers=THREADS) as ex:
        warm_pool(ex, THREADS)
        t0 = time.perf_counter()
        list(ex.map(task, range(count)))
        dt = time.perf_counter() - t0
    return count / dt


def read_small_batch(root, count):
    def task(i):
        p = os.path.join(root, f"f{i:04d}.dat")
        with open(p, "rb") as f:
            data = f.read()
        return len(data)

    with concurrent.futures.ThreadPoolExecutor(max_workers=THREADS) as ex:
        warm_pool(ex, THREADS)
        t0 = time.perf_counter()
        total = sum(ex.map(task, range(count)))
        dt = time.perf_counter() - t0
    assert total == count * 4096
    return count / dt


def read_large_batch(root, nfiles, mb):
    chunk = 1024 * 1024

    def task(i):
        p = os.path.join(root, f"big{i}.bin")
        got = 0
        with open(p, "rb") as f:
            while True:
                b = f.read(chunk)
                if not b:
                    break
                got += len(b)
        return got

    with concurrent.futures.ThreadPoolExecutor(max_workers=nfiles) as ex:
        warm_pool(ex, nfiles)
        t0 = time.perf_counter()
        total = sum(ex.map(task, range(nfiles)))
        dt = time.perf_counter() - t0
    assert total == nfiles * mb * chunk
    return (total / (1024 * 1024)) / dt


def fmt(vals):
    return f"{statistics.median(vals):.1f} ({min(vals):.1f}-{max(vals):.1f})"


remount()
sdir = os.path.join(MOUNT, "small")
ldir = os.path.join(MOUNT, "large")
shutil.rmtree(sdir, ignore_errors=True)
shutil.rmtree(ldir, ignore_errors=True)
os.makedirs(sdir, exist_ok=True)
os.makedirs(ldir, exist_ok=True)

small_write = []
small_read = []
if SMALL_N > 0:
    for t in range(TRIALS):
        sub = os.path.join(sdir, f"run{t}")
        os.makedirs(sub, exist_ok=True)
        small_write.append(write_small_batch(sub, SMALL_N, USE_FSYNC))
        if not USE_FSYNC or LARGE_FILES > 0:
            remount()
            small_read.append(read_small_batch(sub, SMALL_N))

large_read = []
if LARGE_FILES > 0 and LARGE_MB > 0:
    block = os.urandom(1024 * 1024)
    for i in range(LARGE_FILES):
        p = os.path.join(ldir, f"big{i}.bin")
        with open(p, "wb") as f:
            for _ in range(LARGE_MB):
                f.write(block)
    for _ in range(TRIALS):
        remount()
        large_read.append(read_large_batch(ldir, LARGE_FILES, LARGE_MB))

shutil.rmtree(sdir, ignore_errors=True)
shutil.rmtree(ldir, ignore_errors=True)
if os.path.ismount(MOUNT):
    subprocess.run(["umount", MOUNT], check=True)

parts = []
if small_write:
    label = "create_fsync" if USE_FSYNC else "create"
    parts.append(f"{label}={fmt(small_write)} ops/s")
if small_read:
    parts.append(f"read={fmt(small_read)} ops/s")
if large_read:
    parts.append(f"large={fmt(large_read)} MiB/s")
print(f"{CLIENT_VOL:<4} " + "  ".join(parts))
