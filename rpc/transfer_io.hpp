#pragma once
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <grpcpp/support/status.h>

namespace fs = std::filesystem;
constexpr size_t CHUNK_SIZE = 64 * 1024;
inline bool debug = false;

inline const char* address() {
    const char* value = std::getenv("RPC_ADDRESS");
    return value ? value : "127.0.0.1:50051";
}

inline bool valid_name(const std::string& name) {
    return !name.empty() && name != "." && name != ".." &&
           name.find_first_of("/\\") == std::string::npos &&
           name.find('\0') == std::string::npos;
}

inline std::ifstream open_input(const std::string& path) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path, ec))) return {};
    return std::ifstream(path, std::ios::binary);
}

class OutputFile {
    std::string target, directory, temp;
    std::ofstream file;
public:
    explicit OutputFile(const std::string& path) : target(path) {
        directory = fs::path(path).parent_path().string() + "/.part-XXXXXX";
        if (!mkdtemp(directory.data())) { directory.clear(); return; }
        temp = directory + "/data";
        file.open(temp, std::ios::binary);
    }
    ~OutputFile() {
        if (file.is_open()) file.close();
        if (!temp.empty()) std::remove(temp.c_str());
        if (!directory.empty()) rmdir(directory.c_str());
    }
    bool good() const { return file.is_open() && file.good(); }
    bool write(const std::string& data) {
        file.write(data.data(), data.size());
        return file.good();
    }
    bool commit() {
        file.close();
        return file.good() && std::rename(temp.c_str(), target.c_str()) == 0;
    }
};

struct RpcTrace {
    const char* method;
    size_t total = 0;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

    void file(const std::string& name) const {
        if (debug) fprintf(stderr, "[RPC] %s %s\n", method, name.c_str());
    }
    void chunk(const char* direction, size_t n) {
        if (!debug) return;
        total += n;
        fprintf(stderr, "[%s] %s: %zu bytes (total %zu)\n", direction, method, n, total);
    }
    grpc::Status finish(grpc::Status status, bool local_ok = true) const {
        if (debug) {
            double ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            fprintf(stderr, "[RPC] %s: status=%d, %s, %zu bytes, %.3f ms\n",
                    method, int(status.error_code()),
                    status.ok() && local_ok ? "OK" : "FAILED", total, ms);
        }
        return status;
    }
};
