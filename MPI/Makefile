CXX = mpicxx
CXXFLAGS += -std=c++17 -Wall -Wextra -O2

all: transfer

transfer: transfer.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -f transfer

.PHONY: all clean
