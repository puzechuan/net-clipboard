#!/usr/bin/env bash
# 构建 net-clipboard Linux 客户端的 .deb 安装包。
# 用法: ./build-deb.sh [输出目录]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VERSION="1.0.0"
ARCH="$(dpkg --print-architecture)"
OUT="${1:-$ROOT/dist}"
CXX="${CXX:-g++}"
CXXFLAGS="-std=c++17 -O2 -Wall -Wextra -DNDEBUG -pthread"

if ! command -v "$CXX" >/dev/null 2>&1; then
	echo "错误: 未找到 C++ 编译器 $CXX（请先安装 g++）" >&2
	exit 1
fi
if ! command -v dpkg-deb >/dev/null 2>&1; then
	echo "错误: 未找到 dpkg-deb（请在 Debian/Ubuntu 系统构建）" >&2
	exit 1
fi
if ! command -v curl >/dev/null 2>&1; then
	echo "错误: 未找到 curl 命令（请先安装 curl）" >&2
	exit 1
fi

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

CORE_SOURCES=(
	"$ROOT/src/core/crypto.cpp"
	"$ROOT/src/core/json.cpp"
	"$ROOT/src/core/util.cpp"
	"$ROOT/src/core/config.cpp"
	"$ROOT/src/core/http.cpp"
	"$ROOT/src/core/shell_history.cpp"
)

echo "编译 net-clipboardd（客户端同步守护进程 + 本地 Web 面板）..."
"$CXX" $CXXFLAGS \
	"${CORE_SOURCES[@]}" \
	"$ROOT/src/client/clipboard.cpp" \
	"$ROOT/src/client/api.cpp" \
	"$ROOT/src/client/sync.cpp" \
	"$ROOT/src/client/history_sync.cpp" \
	"$ROOT/src/client/panel.cpp" \
	"$ROOT/src/client/daemon.cpp" \
	-o "$WORK/net-clipboardd"

echo "编译 net-clipboard-cli（终端客户端）..."
"$CXX" $CXXFLAGS \
	"${CORE_SOURCES[@]}" \
	"$ROOT/src/client/clipboard.cpp" \
	"$ROOT/src/client/api.cpp" \
	"$ROOT/src/client/sync.cpp" \
	"$ROOT/src/client/history_sync.cpp" \
	"$ROOT/src/cli/main.cpp" \
	-o "$WORK/net-clipboard-cli"

if command -v strip >/dev/null 2>&1; then
	strip --strip-all "$WORK/net-clipboardd" "$WORK/net-clipboard-cli"
fi

mkdir -p "$WORK/pkg/DEBIAN"
install -Dm755 "$WORK/net-clipboardd" "$WORK/pkg/usr/bin/net-clipboardd"
install -Dm755 "$WORK/net-clipboard-cli" "$WORK/pkg/usr/bin/net-clipboard-cli"
for asset in index.html app.css app.js; do
	install -Dm644 "$ROOT/web/$asset" "$WORK/pkg/usr/share/net-clipboard/web/$asset"
done
install -Dm644 "$ROOT/debian/net-clipboard.conf" "$WORK/pkg/etc/net-clipboard.conf"
install -Dm644 "$ROOT/debian/net-clipboard.service" "$WORK/pkg/lib/systemd/system/net-clipboard.service"

sed -e "s/@VERSION@/$VERSION/g" -e "s/@ARCH@/$ARCH/g" \
	"$ROOT/debian/control.in" > "$WORK/pkg/DEBIAN/control"
for script in postinst prerm postrm; do
	install -m755 "$ROOT/debian/$script" "$WORK/pkg/DEBIAN/$script"
done

mkdir -p "$OUT"
DEB="$OUT/net-clipboard_${VERSION}_${ARCH}.deb"
dpkg-deb --build --root-owner-group "$WORK/pkg" "$DEB"
echo "已生成: $DEB"
echo "安装: sudo dpkg -i $DEB"
echo "登录: net-clipboard-cli login <用户名>"
echo "面板: net-clipboard-cli panel（默认 http://127.0.0.1:8765/）"
