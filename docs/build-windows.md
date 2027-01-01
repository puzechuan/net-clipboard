# Windows 客户端编译文档

Windows 桌面端使用 Qt 6（C++17）+ qmake/CMake 构建，源码位于 `windows/`，最终产出单文件可执行程序 `ZETAIClipboard.exe` 与安装程序 `ZETAIClipboard-Setup.exe`。

## 1. 环境要求

| 项目 | 要求 |
|------|------|
| 系统 | Windows 10 / 11 x64 |
| Qt | Qt 6.8.3 MinGW 64-bit（模块：Core、Gui、Widgets、Network） |
| 编译器 | Qt 自带 MinGW-w64 工具链（如 `C:\Qt\Tools\mingw1310_64\bin`）或 CMake + MinGW |
| CMake（可选） | 3.16 及以上（使用 CMake 构建时需要） |
| Python | 3.8+（仅打包单文件 exe / 安装程序时需要） |
| Git Bash（可选） | 使用 `build-mingw.sh` 时需要 |

安装 Qt 时勾选 MSVC 版本也可用 CMake 构建，但本项目脚本默认使用 MinGW 路径。

## 2. 源码结构

```
windows/
├── ZETAIClipboard.pro        # qmake 工程（主程序）
├── CMakeLists.txt            # CMake 工程（等价构建）
├── src/                      # 主程序源码（MainWindow、LoginDialog、ApiClient、ClipboardSync 等）
├── res/                      # 图标、资源 qrc、Windows RC
├── launcher/launcher.cpp     # 单文件 exe 启动器（自解压到本地缓存后启动主程序）
├── installer/installer.cpp   # 安装程序（选择目录释放、支持静默安装）
├── build-mingw.bat / .sh     # qmake + MinGW 一键构建脚本
├── package-single-exe.py     # 打包单文件 exe 与安装程序
├── release/                  # 打包产物（git 忽略）
└── build-package/            # 打包中间目录（git 忽略）
```

## 3. 方式一：qmake 一键构建（推荐）

### 3.1 Windows 批处理

在 `windows/` 目录执行：

```bat
build-mingw.bat C:\Qt\6.8.3\mingw_64 C:\Qt\Tools\mingw1310_64\bin
```

或通过环境变量指定路径：

```bat
set QT_ROOT=C:\Qt\6.8.3\mingw_64
set MINGW_ROOT=C:\Qt\Tools\mingw1310_64\bin
build-mingw.bat
```

脚本行为：

1. 定位 Qt `mingw_64` 目录与 MinGW `bin` 目录（未传参时自动在 `C:\Qt\6.*\mingw_64`、`D:\Qt\6.*\mingw_64` 搜索）。
2. 在 `windows/build-mingw/` 中执行 `qmake ZETAIClipboard.pro -spec win32-g++ "CONFIG+=release"` 与 `mingw32-make -j`。
3. 编译成功后调用 `windeployqt` 收集 Qt 运行库到输出目录。
4. 输出：`windows/build-mingw/release/ZETAIClipboard.exe`（同目录附带 Qt DLL 与插件，可直接运行）。

### 3.2 Git Bash / MSYS2

```bash
cd windows
./build-mingw.sh /c/Qt/6.8.3/mingw_64 /c/Qt/Tools/mingw1310_64/bin
```

输出位置与批处理一致（`windows/build-mingw/release/ZETAIClipboard.exe`）。

### 3.3 编码说明

`.pro` 与 `CMakeLists.txt` 均对 MinGW 设置了 `-finput-charset=UTF-8 -fexec-charset=UTF-8`，源码统一保存为 UTF-8，避免中文界面乱码。

## 4. 方式二：CMake 构建

适合已安装 CMake 或使用 Qt Creator 的场景：

```bash
cmake -S windows -B windows/build-cmake -G "MinGW Makefiles" ^
  -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64 ^
  -DCMAKE_BUILD_TYPE=Release
cmake --build windows/build-cmake -j
```

- 需要 CMake 3.16+ 且 `Qt6` 的 Core/Gui/Widgets/Network 可被 `find_package` 找到（通过 `CMAKE_PREFIX_PATH` 指向 Qt 安装目录）。
- 若 `windeployqt` 在 `QT_ROOT/bin` 下能找到，CMake 会在构建后自动执行部署（输出目录即 `build-cmake/`）。
- 也可以直接用 Qt Creator 打开 `windows/CMakeLists.txt` 选择 MinGW Kit 构建。

## 5. 打包单文件 exe 与安装程序

`package-single-exe.py` 的流程：

1. 复制已编译的 `ZETAIClipboard.exe` 到临时 staging 目录，调用 `windeployqt` 收集 Qt DLL 与插件；
2. 将 staging 全部文件打包为自定义归档（ZTAP1），作为 RCDATA 资源嵌入启动器与安装程序；
3. 用 `windres` + `g++` 编译 `windows/launcher/launcher.cpp`，生成单文件自解压 exe：首次运行解压到 `%LOCALAPPDATA%\ZETAIClipboard\app-<buildId>` 并启动，之后复用缓存；
4. 用 `windres` + `g++` 编译 `windows/installer/installer.cpp`，生成安装程序：界面选择释放目录，支持 `--silent [--dir <目录>]` 静默安装。

### 5.1 默认参数

| 参数 | 默认值 |
|------|--------|
| `--app` | `windows/build-package/release/ZETAIClipboard.exe` |
| `--qt-bin` | `D:/Qt/6.8.3/mingw_64/bin` |
| `--mingw-bin` | `D:/Qt/Tools/mingw1310_64/bin` |
| `--out` | `windows/release/ZETAIClipboard.exe` |
| `--setup-out` | `windows/release/ZETAIClipboard-Setup.exe` |
| `--stage` | `windows/build-package/single/stage` |

> 注意：默认 `--app` 指向 Qt Creator 常见构建目录 `build-package/release/`。若使用第 3 节的 `build-mingw` 脚本，需要显式传入 `--app build-mingw/release/ZETAIClipboard.exe`。

### 5.2 命令示例

在 `windows/` 目录执行（使用 build-mingw 产物，显式指定路径）：

```bash
python package-single-exe.py \
  --app build-mingw/release/ZETAIClipboard.exe \
  --qt-bin C:/Qt/6.8.3/mingw_64/bin \
  --mingw-bin C:/Qt/Tools/mingw1310_64/bin \
  --out release/ZETAIClipboard.exe \
  --setup-out release/ZETAIClipboard-Setup.exe
```

产物：

- `windows/release/ZETAIClipboard.exe`：单文件绿色版，双击即可运行。
- `windows/release/ZETAIClipboard-Setup.exe`：安装程序。

安装程序静默安装示例：

```bat
ZETAIClipboard-Setup.exe --silent --dir "D:\Apps\ZETAIClipboard"
```

### 5.3 版本与发布

- 发布时把 `release/ZETAIClipboard-Setup.exe` 上传到 GitHub / Gitee 的对应 Release（当前 `v1.0.0` 的附件名为 `ZETAIClipboard-Setup.exe`），下载站与网页下载页的链接需保持文件名一致。
- `windows/release/`、`build-mingw/`、`build-cmake/`、`build-package/` 均已被 `windows/.gitignore` 忽略，不需要提交。

## 6. 验证清单

- [ ] `build-mingw/release/ZETAIClipboard.exe` 可直接启动，中文界面无乱码。
- [ ] 首次运行可设置服务器地址（默认 `https://clipboard.zetai.site`）并登录账号。
- [ ] 本机复制文本后能在其他端同步看到；从其他端推送的内容能写入本机剪贴板。
- [ ] `release/ZETAIClipboard.exe` 单文件版可在未安装 Qt 的机器上运行。
- [ ] `release/ZETAIClipboard-Setup.exe` 图形安装与 `--silent --dir` 静默安装均正常。

## 7. 常见问题

| 现象 | 原因 / 处理 |
|------|-------------|
| 提示找不到 `qmake.exe` | 未传 Qt 路径或路径不是 `mingw_64` 目录；传入参数或设置 `QT_ROOT` |
| 提示 PATH 中找不到 `g++` | 未找到 MinGW 工具链；传入 `MINGW_ROOT` 或确认 Qt Tools 下存在 MinGW |
| 运行时缺少 `Qt6Core.dll` 等 DLL | 未执行 `windeployqt` 或直接拷贝了未部署的 exe；使用脚本产物 `build-mingw/release/`，或手动运行 `windeployqt ZETAIClipboard.exe` |
| 打包脚本报找不到 windeployqt | `--qt-bin` 路径错误；应指向 Qt 的 `bin` 目录 |
| 打包脚本报找不到 windres / g++ | `--mingw-bin` 路径错误；应指向 MinGW 的 `bin` 目录 |
| 中文乱码 | 源码不是 UTF-8 保存，或未使用 MinGW 构建配置；保持 UTF-8 并用 `.pro` / `CMakeLists.txt` 默认编译参数 |
| 构建目录冲突 | 删除 `build-mingw/` 或 `build-cmake/` 后重新构建 |
