#include <mpi.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
constexpr int BLOCK = 64 * 1024;
enum Tag { READY = 1, DATA = 2, RESULT = 3 };

static bool valid_name(const std::string& n) {
    return !n.empty() && n != "." && n != ".." &&
           n.find_first_of("/\\") == std::string::npos &&
           n.find('\0') == std::string::npos;
}

static std::ifstream open_input(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path, ec))) return {};
    return std::ifstream(path, std::ios::binary);
}

class OutputFile {
    fs::path target, dir, temp;
    std::ofstream file;
public:
    explicit OutputFile(const fs::path& path) : target(path) {
        std::random_device rd;
        std::error_code ec;
        fs::path base = target.parent_path();
        if (base.empty()) base = ".";
        for (int tries = 0; tries < 16; ++tries) {
            fs::path cand = base / (".part-" + std::to_string(rd()) + "-" + std::to_string(rd()));
            if (fs::create_directory(cand, ec)) {
                dir = cand;
                temp = dir / "data";
                file.open(temp, std::ios::binary);
                break;
            }
        }
    }
    ~OutputFile() {
        if (file.is_open()) file.close();
        std::error_code ec;
        if (!dir.empty()) fs::remove_all(dir, ec);
    }
    bool good() const { return file.is_open() && file.good(); }
    bool write(const char* d, std::size_t n) { file.write(d, n); return file.good(); }
    bool commit() {
        file.close();
        std::error_code ec;
        if (!file.good()) return false;
        fs::rename(temp, target, ec);
        return !ec;
    }
};

struct MpiTrace {
    int rank, peer;
    bool enabled;
    std::size_t total = 0;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();

    void chunk(const char* arrow, int n) {
        if (!enabled) return;
        total += n;
        std::ostringstream os;
        os << "[Rank " << rank << ' ' << arrow << ' ' << peer
           << "] DATA: " << n << " bytes (total " << total << ")\n";
        std::cerr << os.str();
    }
    void done(const char* role, bool ok) const {
        if (!enabled) return;
        double ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        std::ostringstream os;
        os << "[Rank " << rank << "] " << role << ": " << (ok ? "OK" : "FAILED")
           << ", " << total << " bytes, "
           << std::fixed << std::setprecision(3) << ms << " ms\n";
        std::cerr << os.str();
    }
};

static bool send_file(const fs::path& path, int rank, int peer, bool debug) {
    MpiTrace trace{rank, peer, debug};
    auto in = open_input(path);
    int ready = in.is_open(), accepted = 0;
    MPI_Send(&ready, 1, MPI_INT, peer, READY, MPI_COMM_WORLD);
    MPI_Recv(&accepted, 1, MPI_INT, peer, READY, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    if (!ready || !accepted) { trace.done("send", false); return false; }

    char buf[BLOCK];
    while (in.read(buf, BLOCK) || in.gcount() > 0) {
        int n = static_cast<int>(in.gcount());
        MPI_Send(buf, n, MPI_BYTE, peer, DATA, MPI_COMM_WORLD);
        trace.chunk("->", n);
    }
    MPI_Send(buf, 0, MPI_BYTE, peer, DATA, MPI_COMM_WORLD);
    int ok = !in.bad() && in.eof(), saved = 0;
    MPI_Send(&ok, 1, MPI_INT, peer, RESULT, MPI_COMM_WORLD);
    MPI_Recv(&saved, 1, MPI_INT, peer, RESULT, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    bool success = ok && saved;
    trace.done("send", success);
    return success;
}

static bool receive_file(const fs::path& path, int rank, int peer, bool debug) {
    MpiTrace trace{rank, peer, debug};
    int ready = 0, accepted = 0;
    MPI_Recv(&ready, 1, MPI_INT, peer, READY, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    if (!ready) {
        MPI_Send(&accepted, 1, MPI_INT, peer, READY, MPI_COMM_WORLD);
        trace.done("receive", false);
        return false;
    }
    OutputFile out(path);
    accepted = out.good();
    MPI_Send(&accepted, 1, MPI_INT, peer, READY, MPI_COMM_WORLD);
    if (!accepted) { trace.done("receive", false); return false; }

    char buf[BLOCK];
    int n = 0, sent = 0;
    bool ok = true;
    MPI_Status st;
    do {
        MPI_Recv(buf, BLOCK, MPI_BYTE, peer, DATA, MPI_COMM_WORLD, &st);
        MPI_Get_count(&st, MPI_BYTE, &n);
        if (n > 0) {
            if (ok) ok = out.write(buf, n);
            trace.chunk("<-", n);
        }
    } while (n > 0);
    MPI_Recv(&sent, 1, MPI_INT, peer, RESULT, MPI_COMM_WORLD, MPI_STATUS_IGNORE);
    ok = ok && sent && out.commit();
    int saved = ok;
    MPI_Send(&saved, 1, MPI_INT, peer, RESULT, MPI_COMM_WORLD);
    trace.done("receive", ok);
    return ok;
}

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int rank, size;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    bool debug = argc > 1 && std::string(argv[1]) == "-d";
    int i = debug ? 2 : 1;
    std::string cmd = argc == i + 2 ? argv[i] : "";
    std::string path = argc == i + 2 ? argv[i + 1] : "";
    std::string name = fs::path(path).filename().string();
    bool upload = cmd == "upload";

    int valid = rank == 0 && size == 2 && (upload || cmd == "download") &&
                valid_name(name) && (upload || path == name);
    MPI_Bcast(&valid, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (!valid) {
        if (rank == 0)
            std::cerr << "Usage: mpirun -np 2 ./transfer [-d] <upload|download> <file>\n";
        MPI_Finalize();
        return 1;
    }

    std::error_code ec;
    if (rank == 1 || !upload) fs::create_directories(rank == 0 ? "received" : "server_files", ec);
    int dir_ok = !ec, all_ok = 0;
    MPI_Allreduce(&dir_ok, &all_ok, 1, MPI_INT, MPI_MIN, MPI_COMM_WORLD);
    if (!all_ok) {
        if (rank == 0) std::cerr << "Cannot create working directory\n";
        MPI_Finalize();
        return 1;
    }

    bool sender = upload ? rank == 0 : rank == 1;
    fs::path local = rank == 1 ? fs::path("server_files") / name
                               : (upload ? fs::path(path) : fs::path("received") / name);
    if (debug) {
        std::ostringstream os;
        os << "[Rank " << rank << "] " << cmd << ' ' << name
           << " (" << (sender ? "sender" : "receiver") << ")\n";
        std::cerr << os.str();
    }
    int ok = sender ? send_file(local, rank, 1 - rank, debug)
                    : receive_file(local, rank, 1 - rank, debug);
    int result = 0;
    MPI_Allreduce(&ok, &result, 1, MPI_INT, MPI_MIN, MPI_COMM_WORLD);
    if (rank == 0) {
        if (result) std::cout << cmd << ": " << name << '\n';
        else std::cerr << "Transfer failed\n";
    }
    MPI_Finalize();
    return result ? 0 : 1;
}
