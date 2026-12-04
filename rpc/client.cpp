#include <grpcpp/grpcpp.h>
#include "file_transfer.grpc.pb.h"
#include "transfer_io.hpp"

using namespace grpc;
using namespace filetransfer;

static bool upload(FileTransfer::Stub& stub, ClientContext& ctx, const std::string& path) {
    std::string name = fs::path(path).filename().string();
    auto file = open_input(path);
    if (!file.is_open() || !valid_name(name)) { fprintf(stderr, "Cannot open input\n"); return false; }

    RpcTrace trace{"Upload"};
    trace.file(name);
    Reply reply;
    auto stream = stub.Upload(&ctx, &reply);
    Chunk chunk;
    chunk.set_filename(name);
    char buffer[CHUNK_SIZE];
    size_t n;
    bool ok = true;
    do {
        file.read(buffer, sizeof buffer);
        if (file.bad() || (file.fail() && !file.eof())) {
            ctx.TryCancel(); ok = false; break;
        }
        n = file.gcount();
        chunk.set_data(buffer, n);
        ok = stream->Write(chunk);
        if (ok) trace.chunk("C->S", n);
    } while (ok && n == sizeof buffer);

    if (ok) ok = stream->WritesDone();
    Status status = stream->Finish();
    ok = ok && status.ok() && reply.success();
    trace.finish(status, ok);
    if (!ok) {
        fprintf(stderr, "Upload failed: %s\n",
                status.ok() ? "File or stream error" : status.error_message().c_str());
        return false;
    }
    printf("[Client] Uploaded '%s': %s\n", name.c_str(), reply.message().c_str());
    return true;
}

static bool download(FileTransfer::Stub& stub, ClientContext& ctx, const std::string& name) {
    if (!valid_name(name)) { fprintf(stderr, "Invalid filename\n"); return false; }
    OutputFile output("received/" + name);
    if (!output.good()) { fprintf(stderr, "Cannot open output\n"); return false; }

    RpcTrace trace{"Download"};
    trace.file(name);
    Request request;
    request.set_filename(name);
    auto stream = stub.Download(&ctx, request);
    Chunk chunk;
    bool ok = true;
    while (stream->Read(&chunk)) {
        if (chunk.filename() != name || chunk.data().size() > CHUNK_SIZE ||
            !output.write(chunk.data())) {
            ctx.TryCancel();
            ok = false;
            break;
        }
        trace.chunk("S->C", chunk.data().size());
    }

    Status status = stream->Finish();
    ok = ok && status.ok() && output.commit();
    trace.finish(status, ok);
    if (!ok) {
        fprintf(stderr, "Download failed: %s\n",
                status.ok() ? "File or stream error" : status.error_message().c_str());
        return false;
    }
    printf("[Client] Downloaded '%s' to 'received/%s'\n", name.c_str(), name.c_str());
    return true;
}

int main(int argc, char** argv) {
    debug = argc > 1 && std::string(argv[1]) == "-d";
    int arg = debug ? 2 : 1;
    if (argc != arg + 2) {
        fprintf(stderr, "Usage: %s [-d] <upload|download> <filename>\n", argv[0]);
        return 1;
    }
    std::string command = argv[arg];
    if (command != "upload" && command != "download") return 1;
    std::error_code ec;
    fs::create_directories("received", ec);
    if (ec) return 1;

    auto channel = CreateChannel(address(), InsecureChannelCredentials());
    auto stub = FileTransfer::NewStub(channel);
    ClientContext ctx;
    ctx.set_deadline(std::chrono::system_clock::now() + std::chrono::minutes(5));
    if (command == "upload") return upload(*stub, ctx, argv[arg + 1]) ? 0 : 1;
    return download(*stub, ctx, argv[arg + 1]) ? 0 : 1;
}
