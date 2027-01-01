# 文档索引

| 文档 | 说明 |
|------|------|
| [deploy-workers.md](./deploy-workers.md) | Cloudflare Worker（服务端）完整部署文档：D1、迁移、环境变量与密钥、本地调试、首次初始化、自定义域名、定时任务、回滚与排障 |
| [deploy-email-server.md](./deploy-email-server.md) | 邮件发送服务（`workers/email-server/`，Spring Boot 单 jar）：JDK、systemd、HTTPS 反向代理、`/init` 初始化、与 Worker 对接、备份与排障 |
| [build-web.md](./build-web.md) | 网页用户端（`workers/public`）与下载站（`download-site`，Cloudflare Pages）的说明与发布流程 |
| [build-windows.md](./build-windows.md) | Windows 桌面端编译、打包单文件 exe 与安装程序 |
| [build-linux.md](./build-linux.md) | Linux 客户端（守护进程 + CLI + 本地面板）编译、单测、deb 打包与安装配置 |
| [build-android.md](./build-android.md) | Android 客户端（Gradle Kotlin DSL / uni-app x 蒸汽模式）编译与签名说明 |

## 发布前总览

一个完整版本通常涉及以下产物：

| 产物 | 来源目录 | 发布位置 |
|------|----------|----------|
| Worker API + 网页用户端 | `workers/`（静态资源在 `workers/public/`） | `npx wrangler deploy`（`clipboard.zetai.site`） |
| 邮件发送服务 | `workers/email-server/`（jar + systemd 模板） | 独立服务器部署，域名 `esend.zetai.site`（见 `deploy-email-server.md`） |
| 下载站 | `download-site/` | Cloudflare Pages 项目 `net-clipboard-site` |
| Windows 客户端 | `windows/` | GitHub / Gitee Release（`v1.0.0`） |
| Android APK | `app/build-app/`（uni-app x 源码在 `app/source/`） | GitHub / Gitee Release（`v1.0.0`） |
| Linux deb | `linux/` | GitHub / Gitee Release（`v1.0.0`） |

> 发版时如果需要新版本号，需同步修改下载站 `download-site/_worker.js` 与 `workers/public` 对应下载页里的下载基础地址、Worker `workers/src/honoApp/security.js` 中的 `DOWNLOAD_BASE_*` 常量，以及各端安装包名/版本号。
>
> 邮件发送服务 `email-sender` 是 Worker 的外部依赖：部署或更换地址后，需同步 `workers/wrangler.jsonc` 中的 `MAIL_API_URL` 与 Worker Secret（`MAIL_KEY`/`MAIL_USERNAME`/`MAIL_PASSWORD`），详见 `deploy-email-server.md` 第 6 节。
