CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread
LDFLAGS ?= -pthread
PREFIX ?= /usr
DESTDIR ?=

CORE_SOURCES = \
	src/core/crypto.cpp \
	src/core/json.cpp \
	src/core/http.cpp \
	src/core/util.cpp \
	src/core/config.cpp \
	src/core/store.cpp

SERVER_SOURCES = $(CORE_SOURCES) src/server/clipboard.cpp src/server/api.cpp src/server/main.cpp
CLI_SOURCES = $(CORE_SOURCES) src/cli/main.cpp
TEST_SOURCES = $(CORE_SOURCES) src/server/clipboard.cpp src/server/api.cpp tests/test_core.cpp

.PHONY: all test install clean

all: build/net-clipboardd build/net-clipboard-cli

build:
	mkdir -p build

build/net-clipboardd: $(SERVER_SOURCES) | build
	$(CXX) $(CXXFLAGS) $(SERVER_SOURCES) -o $@ $(LDFLAGS)

build/net-clipboard-cli: $(CLI_SOURCES) | build
	$(CXX) $(CXXFLAGS) $(CLI_SOURCES) -o $@ $(LDFLAGS)

build/nc_tests: $(TEST_SOURCES) | build
	$(CXX) $(CXXFLAGS) $(TEST_SOURCES) -o $@ $(LDFLAGS)

test: build/nc_tests
	./build/nc_tests

install: all
	install -Dm755 build/net-clipboardd $(DESTDIR)$(PREFIX)/bin/net-clipboardd
	install -Dm755 build/net-clipboard-cli $(DESTDIR)$(PREFIX)/bin/net-clipboard-cli
	install -Dm644 debian/net-clipboard.conf $(DESTDIR)/etc/net-clipboard.conf
	install -Dm644 debian/net-clipboard.service $(DESTDIR)/lib/systemd/system/net-clipboard.service
	mkdir -p $(DESTDIR)$(PREFIX)/share/net-clipboard/web
	cp -R web/. $(DESTDIR)$(PREFIX)/share/net-clipboard/web/

clean:
	rm -rf build
