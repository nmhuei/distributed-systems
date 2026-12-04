CXX = g++
CXXFLAGS += -std=c++17 -Wall -Wextra -O2 -pthread

all: wordcount

wordcount: wordcount.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -f wordcount

.PHONY: all clean
