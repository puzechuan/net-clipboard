#!/usr/bin/env python3
"""把 Windows 客户端打包成单文件 exe（内嵌 Qt 运行库、插件与主程序）。

用法（在 windows 目录或任意目录执行）：
    python package-single-exe.py
    python package-single-exe.py --app build-package/release/ZETAIClipboard.exe \
        --qt-bin D:/Qt/6.8.3/mingw_64/bin --mingw-bin D:/Qt/Tools/mingw1310_64/bin \
        --out release/ZETAIClipboard.exe --setup-out release/ZETAIClipboard-Setup.exe

流程：
1. 把编译好的 ZETAIClipboard.exe 复制到临时 staging 目录，调用 windeployqt 收集 Qt DLL 与插件；
2. 将 staging 内全部文件打成自定义归档（ZTAP1），作为 RCDATA 资源嵌入启动器与安装程序；
3. 用 windres + g++ 编译 windows/launcher/launcher.cpp，产出单个自解压 exe：首次运行解包到
   %LOCALAPPDATA%\\ZETAIClipboard\\app-<buildId> 并启动主程序，后续启动直接复用缓存；
4. 用 windres + g++ 编译 windows/installer/installer.cpp，产出安装程序 exe：界面中自选释放目录，
   支持 `--silent [--dir <目录>]` 静默安装，默认输出 release/ZETAIClipboard-Setup.exe。
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

WINDOWS_DIR = Path(__file__).resolve().parent
DEFAULT_QT_BIN = Path("D:/Qt/6.8.3/mingw_64/bin")
DEFAULT_MINGW_BIN = Path("D:/Qt/Tools/mingw1310_64/bin")
DEFAULT_APP = WINDOWS_DIR / "build-package" / "release" / "ZETAIClipboard.exe"
DEFAULT_OUT = WINDOWS_DIR / "release" / "ZETAIClipboard.exe"
DEFAULT_SETUP_OUT = WINDOWS_DIR / "release" / "ZETAIClipboard-Setup.exe"
INSTALLER_SRC = WINDOWS_DIR / "installer" / "installer.cpp"
WORK_DIR = WINDOWS_DIR / "build-package" / "single"


def run(cmd: list[str], cwd: Path | None = None) -> None:
    print("[run]", " ".join(str(c) for c in cmd))
    subprocess.run([str(c) for c in cmd], cwd=str(cwd) if cwd else None, check=True)


def deploy(app: Path, qt_bin: Path, stage: Path) -> None:
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    shutil.copy2(app, stage / "ZETAIClipboard.exe")
    windeployqt = qt_bin / "windeployqt.exe"
    if not windeployqt.exists():
        sys.exit(f"[错误] 找不到 windeployqt: {windeployqt}")
    run([
        windeployqt, "--release", "--no-translations", "--no-system-d3d-compiler",
        "--no-opengl-sw", stage / "ZETAIClipboard.exe",
    ])


def build_archive(stage: Path) -> bytes:
    files = sorted(p for p in stage.rglob("*") if p.is_file())
    parts = [b"ZTAP1\x00\x00\x00", struct.pack("<I", len(files))]
    total = 0
    for path in files:
        rel = path.relative_to(stage).as_posix().encode("utf-8")
        data = path.read_bytes()
        total += len(data)
        parts.append(struct.pack("<H", len(rel)))
        parts.append(rel)
        parts.append(struct.pack("<Q", len(data)))
        parts.append(data)
    print(f"[归档] {len(files)} 个文件，原始大小 {total / 1048576:.1f} MB")
    return b"".join(parts)


def compile_launcher(archive: bytes, mingw_bin: Path, out: Path) -> None:
    WORK_DIR.mkdir(parents=True, exist_ok=True)
    build_id = hashlib.sha1(archive).hexdigest()[:10]

    bundle_path = WORK_DIR / "bundle.bin"
    bundle_path.write_bytes(archive)

    launcher_src = (WINDOWS_DIR / "launcher" / "launcher.cpp").read_text(encoding="utf-8")
    launcher_build = WORK_DIR / "launcher.cpp"
    launcher_build.write_text(launcher_src.replace("__BUILD_ID__", build_id), encoding="utf-8")

    icon = WINDOWS_DIR / "res" / "app.ico"
    rc_path = WORK_DIR / "launcher.rc"
    rc_path.write_text(
        f'1 ICON "{icon.as_posix()}"\nZETAIBUNDLE RCDATA "{bundle_path.as_posix()}"\n',
        encoding="utf-8",
    )

    res_obj = WORK_DIR / "launcher_res.o"
    run([mingw_bin / "windres.exe", rc_path, "-O", "coff", "-o", res_obj])

    out.parent.mkdir(parents=True, exist_ok=True)
    gxx = mingw_bin / "g++.exe"
    run([
        gxx, "-O2", "-municode", "-mwindows", "-static", "-static-libgcc", "-static-libstdc++",
        "-finput-charset=UTF-8", "-fexec-charset=UTF-8", "-Wl,-s",
        launcher_build, res_obj, "-o", out, "-lshell32",
    ])
    print(f"[完成] {out}  ({out.stat().st_size / 1048576:.1f} MB, buildId={build_id})")


def compile_installer(archive: bytes, mingw_bin: Path, out: Path) -> None:
    """编译带目录选择界面的安装程序（同样内嵌运行包）。"""
    WORK_DIR.mkdir(parents=True, exist_ok=True)
    bundle_path = WORK_DIR / "bundle.bin"
    bundle_path.write_bytes(archive)

    installer_build = WORK_DIR / "installer_build.cpp"
    installer_build.write_text(INSTALLER_SRC.read_text(encoding="utf-8"), encoding="utf-8")

    icon = WINDOWS_DIR / "res" / "app.ico"
    rc_path = WORK_DIR / "installer.rc"
    rc_path.write_text(
        f'1 ICON "{icon.as_posix()}"\nZETAIBUNDLE RCDATA "{bundle_path.as_posix()}"\n',
        encoding="utf-8",
    )

    res_obj = WORK_DIR / "installer_res.o"
    run([mingw_bin / "windres.exe", rc_path, "-O", "coff", "-o", res_obj])

    out.parent.mkdir(parents=True, exist_ok=True)
    gxx = mingw_bin / "g++.exe"
    run([
        gxx, "-O2", "-municode", "-mwindows", "-static", "-static-libgcc", "-static-libstdc++",
        "-finput-charset=UTF-8", "-fexec-charset=UTF-8", "-Wl,-s",
        installer_build, res_obj, "-o", out,
        "-lole32", "-luuid", "-lshell32", "-luser32", "-lgdi32",
    ])
    print(f"[完成] 安装程序 {out}  ({out.stat().st_size / 1048576:.1f} MB)")


def main() -> None:
    parser = argparse.ArgumentParser(description="打包 Windows 单文件 exe")
    parser.add_argument("--app", type=Path, default=DEFAULT_APP, help="已编译的 ZETAIClipboard.exe")
    parser.add_argument("--qt-bin", type=Path, default=DEFAULT_QT_BIN, help="Qt bin 目录")
    parser.add_argument("--mingw-bin", type=Path, default=DEFAULT_MINGW_BIN, help="MinGW bin 目录")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="输出单文件 exe")
    parser.add_argument("--setup-out", type=Path, default=DEFAULT_SETUP_OUT,
                        help="输出带目录选择的安装程序 exe")
    parser.add_argument("--stage", type=Path, default=WORK_DIR / "stage", help="临时部署目录")
    args = parser.parse_args()

    if not args.app.exists():
        sys.exit(f"[错误] 找不到 {args.app}，请先编译 Windows 客户端")

    deploy(args.app.resolve(), args.qt_bin.resolve(), args.stage.resolve())
    archive = build_archive(args.stage.resolve())
    compile_launcher(archive, args.mingw_bin.resolve(), args.out.resolve())
    compile_installer(archive, args.mingw_bin.resolve(), args.setup_out.resolve())


if __name__ == "__main__":
    main()
