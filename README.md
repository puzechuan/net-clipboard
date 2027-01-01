# ZETAI 剪切板（net-clipboard）

多端剪贴板同步：Cloudflare Worker 提供服务，Windows / Android / Linux / 网页端均为客户端。

## 目录结构

```
workers/              Cloudflare Worker 服务端（API、D1 迁移、单测、wrangler 配置）
web/
  public/             网页用户端（登录、剪贴板主页、控制台、下载页；作为 Worker 静态资源发布）
download-site/        下载站（独立静态站，Cloudflare Pages 项目 net-clipboard-site）
app/
  clipboard-app/      Android 客户端工程（Gradle Kotlin DSL，含 app / clipboard / uts-clipboard-capture 模块）
  android/            早期 Android 离线打包工程（uni-app x 原工程，保留参考）
windows/              Windows 桌面端（Qt/C++，release/ 为打包产物）
linux/                Linux 客户端（C++，net-clipboardd 同步守护 + CLI + 本地面板，deb 打包）
```

## 常用命令

### Worker（workers/）

```bash
cd workers
npm install                 # 首次
npm test                    # vitest 单测
npm run dev                 # 本地 wrangler dev
npm run db:local            # 本地应用 D1 迁移
npm run db:remote           # 远端应用 D1 迁移
npx wrangler deploy         # 部署（静态资源取自 ../web/public）
```

### 下载站（download-site/）

```bash
cd workers
npx wrangler pages deploy ../download-site --project-name=net-clipboard-site --branch=main
```

### Linux（linux/）

```bash
bash linux/run-tests.sh     # 编译并运行单元测试
bash linux/build-deb.sh     # 生成 linux/dist/net-clipboard_<version>_amd64.deb
```

### Windows（windows/）

见 `windows/build-mingw.bat`、`windows/build-mingw.sh`、`windows/package-single-exe.py`，打包产物在 `windows/release/`。

### Android（app/clipboard-app/）

用 Android Studio 打开 `app/clipboard-app`，或命令行构建：

```bash
cd app/clipboard-app
./gradlew :app:assembleArm64Release   # 渠道可选 arm64 / arm32 / x86，类型 Debug / Release
```

`clipboard/libs/*.aar`（uni-app x 原生 SDK 基础库）与 `keystore/`、`keystore.properties` 不入库，准备方式见 `app/clipboard-app/README.md`。旧版离线打包工程在 `app/android/`，说明见 `app/android/README.md`。
