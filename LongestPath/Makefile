CXX = g++
CXXFLAGS += -std=c++17 -Wall -Wextra -O2 -pthread

all: longestpath

longestpath: longestpath.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -f longestpath

.PHONY: all clean
