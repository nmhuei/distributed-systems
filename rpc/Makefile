CXX = g++
CXXFLAGS += -std=c++17 -Wall -Wextra -O2 $(shell pkg-config --cflags grpc++ protobuf)
LDLIBS += $(shell pkg-config --libs grpc++ protobuf)
PROTOC ?= /usr/bin/protoc
GRPC_CPP_PLUGIN ?= /usr/bin/grpc_cpp_plugin

GEN = .build/generated
OBJ = .build/obj
PB = $(GEN)/file_transfer.pb
GRPC = $(GEN)/file_transfer.grpc.pb
OBJS = $(OBJ)/file_transfer.pb.o $(OBJ)/file_transfer.grpc.pb.o

all: server client

proto: $(PB).cc $(PB).h $(GRPC).cc $(GRPC).h

$(PB).cc $(PB).h $(GRPC).cc $(GRPC).h &: file_transfer.proto
	mkdir -p $(GEN)
	$(PROTOC) --cpp_out=$(GEN) --grpc_out=$(GEN) --plugin=protoc-gen-grpc=$(GRPC_CPP_PLUGIN) $<

$(OBJ)/%.o: $(GEN)/%.cc $(PB).h $(GRPC).h
	mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -I$(GEN) -c $< -o $@

server client: %: %.cpp transfer_io.hpp $(OBJS)
	$(CXX) $(CXXFLAGS) -I$(GEN) -o $@ $< $(OBJS) $(LDLIBS)

test: all
	python3 tests/integration.py .

benchmark: all
	python3 tests/benchmark.py

clean:
	rm -f server client
	rm -rf $(GEN) $(OBJ)

.PHONY: all proto test benchmark clean
