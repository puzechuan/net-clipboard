#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX="${CXX:-g++}"
EXTRA_LIBS=""
case "$(uname -s)" in
	MINGW*|MSYS*|CYGWIN*) EXTRA_LIBS="-lbcrypt" ;;
esac
mkdir -p "$ROOT/build"

"$CXX" -std=c++17 -O2 -Wall -Wextra -pthread -I"$ROOT/src" \
	"$ROOT/src/core/crypto.cpp" \
	"$ROOT/src/core/json.cpp" \
	"$ROOT/src/core/util.cpp" \
	"$ROOT/src/core/config.cpp" \
	"$ROOT/src/core/http.cpp" \
	"$ROOT/src/core/shell_history.cpp" \
	"$ROOT/src/client/clipboard.cpp" \
	"$ROOT/src/client/api.cpp" \
	"$ROOT/src/client/sync.cpp" \
	"$ROOT/src/client/history_sync.cpp" \
	"$ROOT/src/client/panel.cpp" \
	"$ROOT/tests/test_core.cpp" \
	-o "$ROOT/build/nc_tests" $EXTRA_LIBS

(cd "$ROOT" && ./build/nc_tests "build/test")
