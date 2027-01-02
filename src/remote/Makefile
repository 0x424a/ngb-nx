# Host build and tests of ngb-remote (src/remote: the LAN remote-control protocol and TCP server; RC16 B1).
#   make -C src/remote test     build and run the tests with ASan + UBSan (loopback sockets only)
#   make -C src/remote tsan     the same with ThreadSanitizer
# The Switch build compiles the same sources into the game (root Makefile); the libnx glue is src/switch/remote.
CXX ?= c++
SAN ?= -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined
WARN := -Wall -Wextra -Wpedantic -Werror
CXXFLAGS ?= -std=c++17 -O1 -g $(WARN) $(SAN)
LDLIBS := -lpthread
BUILD ?= build
T := ../../tests/remote
SRC := remote_proto.cpp remote_server.cpp remote_toml.cpp remote_warp.cpp
HDR := $(wildcard *.hpp)
TESTS := test_remote

all: $(addprefix $(BUILD)/,$(TESTS))

$(BUILD)/test_%: $(T)/test_%.cpp $(SRC) $(HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DNGB_TEST_NAME='"$*"' -I. $< $(SRC) -o $@ $(LDLIBS)

test: all
	@set -e; for t in $(TESTS); do "$(BUILD)/$$t"; done

tsan:
	$(MAKE) --no-print-directory BUILD=build/tsan SAN="-fsanitize=thread" test

clean:
	rm -rf $(BUILD)

.PHONY: all test tsan clean
