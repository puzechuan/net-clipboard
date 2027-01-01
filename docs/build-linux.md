# Linux 客户端编译文档

Linux 端是纯 C++17 客户端（无第三方开发库依赖），包含：

- `net-clipboardd`：后台同步守护进程 + 本地 Web 面板（线程监听本机/局域网端口）；
- `net-clipboard-cli`：终端命令行工具（登录、读写剪贴板、历史、设备、配置、面板地址、shell 历史同步等）。

HTTPS 请求通过 fork/exec 调用系统 `curl` 完成，因此运行时依赖 `curl` 命令，而不是链接 libcurl。

## 1. 环境要求

构建机建议 Debian / Ubuntu（也支持在 Windows Git Bash + MinGW 下编译运行单元测试，仅用于开发验证）。

```bash
sudo apt-get update
sudo apt-get install -y g++ make cmake dpkg-dev curl
# 可选：图形会话下读写系统剪贴板
sudo apt-get install -y xclip        # X11
# 或 sudo apt-get install -y wl-clipboard   # Wayland
```

| 依赖 | 用途 |
|------|------|
| `g++`（支持 C++17） | 编译源码 |
| `make` 或 `cmake` | 构建 |
| `dpkg-deb`（`dpkg-dev`） | 生成 deb 包 |
| `curl` | 运行时访问云端 API（deb 运行时依赖） |
| `xclip` / `xsel` / `wl-clipboard` | 可选，读写 X11/Wayland 剪贴板；缺失时回退内置缓冲区 backend |
| `bash` / `zsh` / `fish` | 可选，shell 历史命令同步功能 |

## 2. 源码结构

```
linux/
├── src/
│   ├── core/        # 基础库：crypto（SHA-256/HMAC/随机）、json、util、config、http（本地面板 HTTP 解析）、shell_history
│   ├── client/      # 客户端：api（curl 调用云端）、clipboard（剪贴板后端）、sync（同步引擎）、history_sync（shell 历史同步）、panel（本地面板）、daemon（守护进程入口）
│   └── cli/main.cpp # 命令行工具
├── tests/test_core.cpp  # 单元测试（当前 148 项，含本地 Mock 服务器与面板端到端测试）
├── web/             # 本地 Web 面板前端（index.html / app.css / app.js），安装到 /usr/share/net-clipboard/web
├── debian/          # 打包脚本与配置：control.in、net-clipboard.conf、net-clipboard.service、postinst/prerm/postrm
├── build-deb.sh     # 生成 deb 包
├── run-tests.sh     # 编译并运行单元测试
├── Makefile         # 直接构建 net-clipboardd / net-clipboard-cli / nc_tests
├── CMakeLists.txt   # CMake 构建
└── dist/            # deb 输出目录（git 忽略）
```

## 3. 构建

### 3.1 直接编译（Makefile）

在 `linux/` 目录执行：

```bash
cd linux
make -j$(nproc)
# 产物：
#   build/net-clipboardd
#   build/net-clipboard-cli
```

清理：`make clean`。安装到系统（不使用 deb 时）：

```bash
sudo make install
# 默认安装到 /usr/bin、/usr/share/net-clipboard/web、/etc/net-clipboard.conf、/lib/systemd/system/net-clipboard.service
# 可用 PREFIX / DESTDIR 覆盖
```

### 3.2 CMake 构建（可选）

```bash
cd linux
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake -j
```

### 3.3 编译选项

默认使用 `-std=c++17 -O2 -Wall -Wextra -pthread`（Makefile 中可用 `CXX` / `CXXFLAGS` 覆盖）。运行测试在 Windows Git Bash 下会自动追加 `-lbcrypt`。

## 4. 单元测试

```bash
cd linux
bash run-tests.sh
# 或 make test
```

脚本会编译 `src/core/*`（除不需要的）、`src/client/*`（含 panel）与 `tests/test_core.cpp` 为 `build/nc_tests`，并以 `build/test` 作为临时工作目录运行。

测试覆盖：

- crypto（SHA-256 / HMAC 向量、随机 token）、json、util（路径、base64 等）、config（系统配置 + 用户配置合并、保存、panel 配置）
- clipboard 后端检测与内部缓冲区回退
- api 客户端与同步引擎（通过本地 Mock HTTP 服务，强制校验 `X-Client: linux` 与 `source: linux`）
- HTTP 请求解析与响应序列化
- 本地面板端到端（静态页面、X-NC-Panel 头、Host 校验、令牌校验、登录/配置/剪贴板接口）
- shell 历史同步（解析 bash/zsh/fish 历史、配置项归一化等）

## 5. 打包 deb

### 5.1 构建

```bash
cd linux
bash build-deb.sh [输出目录]     # 默认输出到 linux/dist/
# 输出示例：linux/dist/net-clipboard_1.0.0_amd64.deb
```

脚本流程：

1. 使用 `g++ -std=c++17 -O2 -DNDEBUG -pthread` 分别编译 `net-clipboardd` 与 `net-clipboard-cli`（并 `strip`）；
2. 组装 deb 目录：二进制到 `/usr/bin/`、面板前端到 `/usr/share/net-clipboard/web/`、默认配置到 `/etc/net-clipboard.conf`、systemd 单元到 `/lib/systemd/system/net-clipboard.service`；
3. 由 `debian/control.in` 生成控制文件（版本号 `VERSION`、架构由 `dpkg --print-architecture` 决定）；
4. `dpkg-deb --build --root-owner-group` 生成安装包。

版本号当前在 `build-deb.sh` 顶部的 `VERSION="1.0.0"` 中维护；升级版本时修改此处，并同步 Release 附件名与下载页链接。

### 5.2 安装与卸载

```bash
sudo dpkg -i dist/net-clipboard_1.0.0_amd64.deb
# 如缺依赖：sudo apt-get -f install
```

`postinst` 会：

- 把 systemd 服务的 `User=` 设置为执行 sudo 的桌面用户（`SUDO_USER`），若以 root 直接安装则以 root 运行；
- 记录安装会话的 `DISPLAY`、`XAUTHORITY`、`WAYLAND_DISPLAY`、`XDG_RUNTIME_DIR` 到 `/etc/default/net-clipboard`（已有值不覆盖），供服务访问图形剪贴板；
- 启用并启动 `net-clipboard.service`。

卸载：

```bash
sudo dpkg -r net-clipboard      # 保留用户配置
sudo dpkg -P net-clipboard      # 彻底卸载（postrm 清理）
```

### 5.3 服务管理

```bash
systemctl status net-clipboard.service
sudo systemctl restart net-clipboard.service
journalctl -u net-clipboard -f
```

服务启动命令为 `/usr/bin/net-clipboardd --config /etc/net-clipboard.conf`，并读取 `/etc/default/net-clipboard` 环境文件。

> 图形剪贴板提示：无图形会话的服务器上（无 `DISPLAY`/`WAYLAND_DISPLAY` 且未安装 xclip/wl-copy）客户端会自动使用 internal 内置缓冲区，仍可通过 CLI 与面板正常同步文本；在桌面环境安装 `xclip` 或 `wl-clipboard` 并确保 `/etc/default/net-clipboard` 中有正确的 `DISPLAY`/`XDG_RUNTIME_DIR` 后重启服务即可访问系统剪贴板。

## 6. 安装后配置与使用

系统级默认配置 `/etc/net-clipboard.conf`（INI），用户级配置 `~/.config/net-clipboard/config.json`（权限 0600，同键以用户配置优先）。`server` 默认 `https://clipboard.zetai.site`。

常用 CLI 命令：

```bash
net-clipboard-cli set-server https://clipboard.zetai.site   # 设置服务器地址（Linux 端不初始化管理员，直接作为客户端登录）
net-clipboard-cli login <用户名>                             # 交互输入密码登录
net-clipboard-cli whoami                                    # 当前登录账号
net-clipboard-cli status                                    # 运行状态
net-clipboard-cli print                                     # 打印本机剪贴板
echo hello | net-clipboard-cli set                          # 写入本机剪贴板并同步
net-clipboard-cli sync                                      # 手动触发一次同步
net-clipboard-cli history [数量]                             # 查看云端历史
net-clipboard-cli devices                                   # 已登录设备列表
net-clipboard-cli delete <id> / clear                       # 删除/清空历史
net-clipboard-cli config [键] [值]                           # 查看/修改配置
net-clipboard-cli config panel_bind 0.0.0.0                 # 面板开放局域网访问（务必同时设置令牌）
net-clipboard-cli config panel_token auto                   # 生成面板访问令牌
net-clipboard-cli panel [--open]                            # 显示面板地址/令牌，--open 调用 xdg-open 打开
net-clipboard-cli install-hooks [bash|zsh|fish]             # 安装 shell 历史命令钩子
net-clipboard-cli uninstall-hooks [bash|zsh|fish]           # 卸载钩子
```

本地 Web 面板默认 `http://127.0.0.1:8765/`（`panel_enabled=true`、`panel_port=8765`）。安全规则：

- 仅监听 `panel_bind` 指定地址，默认 `127.0.0.1` 仅本机可访问；
- 开放到 `0.0.0.0` 时必须配置 `panel_token`，浏览器打开后需输入令牌，API 请求需携带 `X-NC-Panel: 1` 与 `X-NC-Panel-Token`；
- 修改 `panel_enabled` / `panel_port` / `panel_bind` / `panel_token` 后需重启 `net-clipboardd`。

Shell 历史同步默认关闭（`history_sync_enabled=false`）；开启后只上传开启之后新增的命令，bash 实时捕获需执行 `install-hooks`，zsh/fish 在 shell 钩子配置后生效。

## 7. 验证清单

- [ ] `bash run-tests.sh` 全部通过（148 项）。
- [ ] `make` 成功生成 `build/net-clipboardd` 与 `build/net-clipboard-cli`。
- [ ] `bash build-deb.sh` 生成 deb，`dpkg-deb -I` 查看依赖为 `libc6, libstdc++6, curl`。
- [ ] `sudo dpkg -i` 后 `systemctl is-active net-clipboard.service` 为 active。
- [ ] `net-clipboard-cli set-server`、`login`、`status`、`print` 正常。
- [ ] 浏览器/curl 访问面板（默认 127.0.0.1:8765）正常，开放局域网时无令牌返回 401、带令牌返回 200。

## 8. 常见问题

| 现象 | 原因 / 处理 |
|------|-------------|
| 编译报找不到头文件 / C++17 特性错误 | g++ 版本过旧，升级到支持 C++17 的 g++（如 Ubuntu 22.04+ 自带版本） |
| `build-deb.sh` 提示未找到 `dpkg-deb` | 在非 Debian/Ubuntu 系统执行，需在 Debian 系构建或安装 `dpkg-dev` |
| deb 安装后服务无法访问图形剪贴板 | 无图形会话或未安装 xclip/wl-clipboard；检查 `/etc/default/net-clipboard` 的 `DISPLAY`/`WAYLAND_DISPLAY`/`XDG_RUNTIME_DIR` |
| 面板打不开（本机） | 确认 `panel_enabled=true` 且服务已重启；`ss -ltnp \| grep 8765` 查看监听；`journalctl -u net-clipboard` 看启动日志 |
| 局域网访问面板返回 401 `panel_token_required` | `panel_bind` 非回环时必须先在浏览器输入令牌，API 需带 `X-NC-Panel-Token` |
| 面板提示仅允许回环地址 | Host 头必须是回环地址、监听 IP 或字面 IP，禁止使用域名访问 |
| 登录失败 | 确认 `set-server` 指向可访问的服务端，且账号已存在；Linux 端不提供管理员初始化，请先在网页端完成初始化或注册 |
| 同步不生效 | `status` 查看登录与配置状态；确认 `auto_upload`/`auto_download` 与 `poll_interval`；查看 `journalctl -u net-clipboard` 日志 |
