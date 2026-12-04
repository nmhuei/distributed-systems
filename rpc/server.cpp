#include <grpcpp/grpcpp.h>
#include "file_transfer.grpc.pb.h"
#include "transfer_io.hpp"

using namespace grpc;
using namespace filetransfer;

class FileTransferImpl final : public FileTransfer::Service {
    Status Upload(ServerContext* ctx, ServerReader<Chunk>* stream, Reply* reply) override {
        RpcTrace trace{"Upload"};
        Chunk chunk;
        if (!stream->Read(&chunk) || !valid_name(chunk.filename()))
            return trace.finish({StatusCode::INVALID_ARGUMENT, "Missing or invalid filename"});

        std::string name = chunk.filename();
        trace.file(name);
        OutputFile output("server_files/" + name);
        if (!output.good())
            return trace.finish({StatusCode::INTERNAL, "Cannot open output"});

        do {
            if (chunk.filename() != name || chunk.data().size() > CHUNK_SIZE)
                return trace.finish({StatusCode::INVALID_ARGUMENT, "Invalid chunk"});
            if (!output.write(chunk.data()))
                return trace.finish({StatusCode::INTERNAL, "Write failed"});
            trace.chunk("C->S", chunk.data().size());
        } while (stream->Read(&chunk));

        if (ctx->IsCancelled())
            return trace.finish({StatusCode::CANCELLED, "Upload cancelled"});
        if (!output.commit())
            return trace.finish({StatusCode::INTERNAL, "Commit failed"});
        reply->set_success(true);
        reply->set_message("Upload successful");
        return trace.finish(Status::OK);
    }

    Status Download(ServerContext* ctx, const Request* request, ServerWriter<Chunk>* stream) override {
        RpcTrace trace{"Download"};
        std::string name = request->filename();
        trace.file(name);
        if (!valid_name(name))
            return trace.finish({StatusCode::INVALID_ARGUMENT, "Invalid filename"});

        auto file = open_input("server_files/" + name);
        if (!file.is_open())
            return trace.finish({StatusCode::NOT_FOUND, "File not found or unreadable"});

        Chunk chunk;
        chunk.set_filename(name);
        char buffer[CHUNK_SIZE];
        while (file.read(buffer, sizeof buffer) || file.gcount() > 0) {
            chunk.set_data(buffer, file.gcount());
            if (!stream->Write(chunk))
                return trace.finish({StatusCode::CANCELLED, "Download interrupted"});
            trace.chunk("S->C", chunk.data().size());
        }
        if (file.bad() || (file.fail() && !file.eof()))
            return trace.finish({StatusCode::INTERNAL, "Read failed"});
        if (ctx->IsCancelled())
            return trace.finish({StatusCode::CANCELLED, "Download cancelled"});
        return trace.finish(Status::OK);
    }
};

int main(int argc, char** argv) {
    debug = argc == 2 && std::string(argv[1]) == "-d";
    if (argc != 1 && !debug) {
        fprintf(stderr, "Usage: %s [-d]\n", argv[0]);
        return 1;
    }
    std::error_code ec;
    fs::create_directories("server_files", ec);
    if (ec) return 1;

    FileTransferImpl service;
    ServerBuilder builder;
    builder.AddListeningPort(address(), InsecureServerCredentials());
    builder.RegisterService(&service);
    auto server = builder.BuildAndStart();
    if (!server) return 1;
    printf("[Server] listening on %s\n", address());
    fflush(stdout);
    server->Wait();
}
