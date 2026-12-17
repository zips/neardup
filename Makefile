CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror
SANITIZE ?= -g -fsanitize=address,undefined -fno-sanitize-recover=all

all: neardup

neardup: src/main.cpp src/neardup.cpp src/neardup.hpp ; $(CXX) $(CXXFLAGS) -o $@ src/main.cpp src/neardup.cpp

test_bin: tests/test_neardup.cpp src/neardup.cpp src/neardup.hpp ; $(CXX) $(CXXFLAGS) $(SANITIZE) -o $@ tests/test_neardup.cpp src/neardup.cpp

test: test_bin neardup ; ./test_bin && sh tests/cli_test.sh

clean: ; rm -f neardup test_bin

.PHONY: all test clean
