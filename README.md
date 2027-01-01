# ZETAI 剪切板（net-clipboard）

多端剪贴板同步：Cloudflare Worker 提供服务，Windows / Android / Linux / 网页端均为客户端。

## 目录结构

```
workers/              Cloudflare Worker 服务端（API、D1 迁移、单测、wrangler 配置）
  public/             网页用户端静态资源（登录、剪贴板主页、控制台、下载页；随 Worker 一起发布）
  email-server/       邮件发送服务（Spring Boot 单 jar + systemd/反代部署模板，供 Worker 发送验证码邮件）
download-site/        下载站（独立静态站，Cloudflare Pages 项目 net-clipboard-site）
app/
  source/             uni-app x 客户端源码（Vapor 模式：页面、common、uni_modules 原生 UTS 插件）
  build-app/          Android 客户端工程（Gradle Kotlin DSL，含 app / clipboard / uts-clipboard-capture 模块）
windows/              Windows 桌面端（Qt/C++，release/ 为打包产物）
linux/                Linux 客户端（C++，net-clipboardd 同步守护 + CLI + 本地面板，deb 打包）
```

## 文档

详细的部署与编译说明见 `docs/`：

- [docs/README.md](docs/README.md)：文档索引与发版产物总览
- [docs/deploy-workers.md](docs/deploy-workers.md)：Worker 部署（D1、迁移、变量/Secret、初始化管理员、域名、定时任务、回滚与排障）
- [docs/deploy-email-server.md](docs/deploy-email-server.md)：邮件发送服务（email-sender）部署（JDK、systemd、HTTPS 反代、`/init` 初始化、对接 Worker、备份与排障）
- [docs/build-web.md](docs/build-web.md)：网页用户端与下载站（Pages）说明及发布
- [docs/build-windows.md](docs/build-windows.md)：Windows 客户端编译与单文件 exe 打包
- [docs/build-linux.md](docs/build-linux.md)：Linux 客户端编译、测试与 deb 打包
- [docs/build-android.md](docs/build-android.md)：Android 客户端编译与签名

## 常用命令

### Worker（workers/）

```bash
cd workers
npm install                 # 首次
npm test                    # vitest 单测
npm run dev                 # 本地 wrangler dev
npm run db:local            # 本地应用 D1 迁移
npm run db:remote           # 远端应用 D1 迁移
npx wrangler deploy         # 部署（包含 workers/public 静态资源）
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

### Android（app/build-app/）

uni-app x 前端与 UTS 插件源码在 `app/source/`；用 Android Studio 打开 `app/build-app` 构建 APK（前端改动需重新导出覆盖 assets，见 `app/source/README.md`），或命令行构建：

```bash
cd app/build-app
./gradlew :app:assembleArm64Release   # 渠道可选 arm64 / arm32 / x86，类型 Debug / Release
```

`clipboard/libs/*.aar`（uni-app x 原生 SDK 基础库）与 `keystore/`、`keystore.properties` 不入库，准备方式见 `app/build-app/README.md`。
