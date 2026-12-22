#!/usr/bin/env bash
# ZETAI剪切板 Windows 客户端 MinGW 构建脚本（Git Bash / MSYS2 环境）
# 用法: ./build-mingw.sh [Qt-mingw_64目录] [MinGW工具链bin目录]
#   ./build-mingw.sh /c/Qt/6.8.3/mingw_64 /c/Qt/Tools/mingw1310_64/bin
# 也可用环境变量 QT_ROOT / MINGW_ROOT 指定。

set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
QT_DIR="${1:-$QT_ROOT}"
MINGW_DIR="${2:-$MINGW_ROOT}"

if [ -z "$QT_DIR" ]; then
  for c in /c/Qt/6.*/mingw_64 /d/Qt/6.*/mingw_64; do
    [ -x "$c/bin/qmake.exe" ] && QT_DIR="$c" && break
  done
fi
if [ -z "$QT_DIR" ] || [ ! -x "$QT_DIR/bin/qmake.exe" ]; then
  echo "[错误] 未找到 Qt MinGW 版，请传入 mingw_64 目录或设置 QT_ROOT。" >&2
  exit 1
fi

if [ -z "$MINGW_DIR" ]; then
  for c in "$QT_DIR/../../Tools/"mingw*/bin "$QT_DIR/../Tools/"mingw*/bin; do
    [ -x "$c/g++.exe" ] && MINGW_DIR="$c" && break
  done
fi
[ -n "$MINGW_DIR" ] && export PATH="$MINGW_DIR:$PATH"
export PATH="$QT_DIR/bin:$PATH"

command -v g++ >/dev/null || { echo "[错误] PATH 中找不到 g++，请安装 MinGW-w64。" >&2; exit 1; }
g++ --version | head -1

BUILD_DIR="$HERE/build-mingw"
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
qmake "$HERE/ZETAIClipboard.pro" -spec win32-g++ "CONFIG+=release"
mingw32-make -j"$(nproc)"

if [ -x "$QT_DIR/bin/windeployqt.exe" ]; then
  echo "[部署] 收集 Qt 运行库..."
  "$QT_DIR/bin/windeployqt.exe" --no-translations --no-system-d3d-compiler --no-opengl-sw \
    "$BUILD_DIR/release/ZETAIClipboard.exe"
fi
echo "[完成] $BUILD_DIR/release/ZETAIClipboard.exe"
