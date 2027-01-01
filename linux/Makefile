CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread
LDFLAGS ?= -pthread
PREFIX ?= /usr
DESTDIR ?=

CORE_SOURCES = \
	src/core/crypto.cpp \
	src/core/json.cpp \
	src/core/util.cpp \
	src/core/config.cpp \
	src/core/http.cpp \
	src/core/shell_history.cpp

CLIENT_SOURCES = $(CORE_SOURCES) \
	src/client/clipboard.cpp \
	src/client/api.cpp \
	src/client/sync.cpp \
	src/client/history_sync.cpp

DAEMON_SOURCES = $(CLIENT_SOURCES) src/client/panel.cpp src/client/daemon.cpp
CLI_SOURCES = $(CLIENT_SOURCES) src/cli/main.cpp
TEST_SOURCES = $(CLIENT_SOURCES) src/client/panel.cpp tests/test_core.cpp

.PHONY: all test install clean

all: build/net-clipboardd build/net-clipboard-cli

build:
	mkdir -p build

build/net-clipboardd: $(DAEMON_SOURCES) | build
	$(CXX) $(CXXFLAGS) $(DAEMON_SOURCES) -o $@ $(LDFLAGS)

build/net-clipboard-cli: $(CLI_SOURCES) | build
	$(CXX) $(CXXFLAGS) $(CLI_SOURCES) -o $@ $(LDFLAGS)

build/nc_tests: $(TEST_SOURCES) | build
	$(CXX) $(CXXFLAGS) $(TEST_SOURCES) -o $@ $(LDFLAGS)

test: build/nc_tests
	./build/nc_tests

install: all
	install -Dm755 build/net-clipboardd $(DESTDIR)$(PREFIX)/bin/net-clipboardd
	install -Dm755 build/net-clipboard-cli $(DESTDIR)$(PREFIX)/bin/net-clipboard-cli
	install -Dm644 web/index.html $(DESTDIR)$(PREFIX)/share/net-clipboard/web/index.html
	install -Dm644 web/app.css $(DESTDIR)$(PREFIX)/share/net-clipboard/web/app.css
	install -Dm644 web/app.js $(DESTDIR)$(PREFIX)/share/net-clipboard/web/app.js
	install -Dm644 debian/net-clipboard.conf $(DESTDIR)/etc/net-clipboard.conf
	install -Dm644 debian/net-clipboard.service $(DESTDIR)/lib/systemd/system/net-clipboard.service

clean:
	rm -rf build
