CXX = g++
CXXFLAGS += -std=c++17 -Wall -Wextra -O2 -pthread

all: wordcount

wordcount: wordcount.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

test: all
	python3 tests/integration.py .

clean:
	rm -f wordcount

.PHONY: all test clean
