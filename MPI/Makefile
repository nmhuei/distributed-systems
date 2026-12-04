CXX = mpicxx
CXXFLAGS += -std=c++17 -Wall -Wextra -O2

all: transfer

transfer: transfer.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

test: all
	python3 tests/integration.py .

clean:
	rm -f transfer

.PHONY: all test clean
