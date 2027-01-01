# Cloudflare Worker 部署文档

本文档说明如何从零部署 ZETAI 剪切板服务端（Cloudflare Worker + D1 + 静态资源 `workers/public`），以及本地开发、初始化管理员、更新发布、回滚和排障。

> 注册、找回密码等邮箱验证码依赖独立的邮件发送服务 `email-sender`（`workers/email-server/`，对外地址 `https://esend.zetai.site`）。该服务的部署、初始化与对接步骤见 [`docs/deploy-email-server.md`](./deploy-email-server.md)；本文第 4.5 节只列出与 Worker 相关的配置对应关系。

## 1. 架构概览

```
workers/
├── wrangler.jsonc        # Worker 配置：入口、静态资源、D1、自定义域名、Cron
├── src/
│   ├── index.js          # 入口：fetch 交给 honoApp，scheduled 执行定时清理
│   ├── crypto.js         # PBKDF2 / SHA-256 / 随机令牌
│   ├── honoApp/
│   │   ├── index.js      # Hono 应用：/api 路由挂载、CORS、错误处理
│   │   ├── security.js   # 访问策略：会话校验、公开路由、静态资源白名单、页面映射
│   │   └── http.js       # 统一响应工具
│   └── service/          # 业务服务：用户、剪贴板、设备、控制台、初始化、发信、清理
├── migrations/           # D1 数据库迁移（0001~0008）
├── test/                 # vitest + Cloudflare 测试
├── email-server/         # 邮件发送服务（独立部署，见 docs/deploy-email-server.md）
│   ├── email-sender.jar  # Spring Boot 可执行 jar（构建产物，不入库）
│   ├── deploy/           # systemd 单元与环境变量模板
│   └── README.md         # 服务接口 / 参数 / 错误码说明
├── package.json
└── .dev.vars.example     # 本地环境变量模板（复制为 .dev.vars 使用）
```

部署后的 Worker 负责：

- 提供 `/api/*` JSON 接口（登录、注册、剪贴板同步、历史、设备、控制台等）。
- 通过 `ASSETS` 绑定直接提供 `workers/public/` 下的静态资源（网页用户端），并做访问策略校验。
- 使用 D1（绑定名 `DB`，数据库 `net-clipboard-db`）保存用户、会话、剪贴板、验证码与系统设置。
- 每周执行一次定时清理（Cron：UTC 周日 18:00 = 北京时间周一 02:00），删除 7 天前的剪贴板记录、过期会话与过期验证码。
- 通过 HTTPS 调用邮件发送服务 `email-sender`（`MAIL_API_URL`）投递邮箱验证码，见 `docs/deploy-email-server.md`。

## 2. 前置条件

| 项目 | 要求 |
|------|------|
| 操作系统 | Windows / macOS / Linux 均可（命令以 Git Bash / bash 为例） |
| Node.js | 20 或更高（建议使用 LTS），自带 npm |
| Cloudflare 账号 | 已开通 Workers 与 D1 |
| 自定义域名（可选） | 域名已托管在 Cloudflare（本项目为 `zetai.site`） |
| 认证方式 | `npx wrangler login` 浏览器授权，或使用环境变量 `CLOUDFLARE_API_TOKEN`（需 Workers、D1 编辑权限） |
| 邮件发送服务（发验证码需要） | `workers/email-server/` 部署的 `email-sender`，对外 HTTPS 地址 `https://esend.zetai.site/email/send`；部署步骤见 `docs/deploy-email-server.md` |

首次准备：

```bash
cd workers
npm install
npx wrangler login        # 或者导出 CLOUDFLARE_API_TOKEN
npx wrangler whoami       # 确认当前账号
```

## 3. 创建与配置 D1 数据库

### 3.1 创建数据库

```bash
cd workers
npx wrangler d1 create net-clipboard-db
```

命令会输出 `database_id`。把它填进 `wrangler.jsonc` 的 `d1_databases[0].database_id`：

```jsonc
"d1_databases": [
    {
        "binding": "DB",
        "database_name": "net-clipboard-db",
        "database_id": "d1c820ea-2e63-4d2d-b577-a8282107650c",
        "migrations_dir": "migrations"
    }
]
```

> 已有数据库（如从旧环境复制）可直接复用 `database_id`；新环境必须替换为自己创建的值，否则部署或迁移会报找不到数据库。

### 3.2 数据库迁移

迁移文件按编号顺序存放于 `workers/migrations/`：

| 文件 | 内容 |
|------|------|
| `0001_create_clipboard.sql` | 剪贴板记录表 |
| `0002_users.sql` | 用户表 |
| `0003_sessions.sql` | 会话表 |
| `0004_email_codes.sql` | 邮箱验证码表 |
| `0005_console.sql` | 控制台相关表/设置 |
| `0006_clipboard_device.sql` | 剪贴板设备字段 |
| `0007_session_activity.sql` | 会话最近活跃时间 |
| `0008_device_id.sql` | 设备 ID 字段 |

常用命令：

```bash
npm run db:local     # 应用到本地 Miniflare D1（wrangler dev 使用）
npm run db:remote    # 应用到线上 D1
# 等价写法
npx wrangler d1 migrations apply net-clipboard-db --local
npx wrangler d1 migrations apply net-clipboard-db --remote
```

新增迁移时在 `migrations/` 下按编号递增创建 `.sql` 文件，然后分别执行 local / remote 应用，不要修改已应用的旧迁移文件。

## 4. 环境变量与密钥

### 4.1 普通变量（`wrangler.jsonc` → `vars`）

| 变量 | 默认值 | 说明 |
|------|--------|------|
| `MAX_CONTENT_LENGTH` | `100000` | 单条剪贴板内容长度上限（字符） |
| `PASSWORD_ITERATIONS` | `60000` | PBKDF2 迭代次数（有效范围 1000~1000000，否则回退默认值） |
| `MAIL_API_URL` | `https://esend.zetai.site/email/send` | 发信服务 HTTP 接口地址 |
| `MAIL_HOST` | `smtp.163.com` | SMTP 主机 |
| `MAIL_PORT` | `465` | SMTP 端口 |
| `MAIL_SSL` | `true` | 是否使用 SSL |
| `MAIL_NICKNAME` | `ZETAI剪切板` | 发件人昵称 |
| `EMAIL_CODE_TTL` | `600` | 邮箱验证码有效期（秒） |
| `EMAIL_CODE_COOLDOWN` | `60` | 同邮箱发送间隔（秒） |
| `INIT_SECRET_SHA256` | 已配置摘要 | 初始化密钥的 SHA-256 摘要（小写十六进制），不保存明文 |

修改 `vars` 后需要重新 `npx wrangler deploy` 才会生效。

### 4.2 敏感密钥（Secret）

发信服务凭证通过 Secret 注入，不要写进 `wrangler.jsonc`：

| Secret | 说明 |
|--------|------|
| `MAIL_KEY` | 发信服务 API Key |
| `MAIL_USERNAME` | 发信邮箱账号 |
| `MAIL_PASSWORD` | 发信邮箱密码/授权码 |

线上设置：

```bash
cd workers
npx wrangler secret put MAIL_KEY
npx wrangler secret put MAIL_USERNAME
npx wrangler secret put MAIL_PASSWORD
```

每条命令会提示输入值；查看已有 Secret 列表：`npx wrangler secret list`（只显示名称，不显示值）。

> 未配置 `MAIL_KEY` / `MAIL_USERNAME` / `MAIL_PASSWORD` / `MAIL_HOST` 时，注册、找回密码等需要发验证码的接口会返回 503「邮件服务未配置，请联系管理员」。

### 4.3 初始化密钥 `INIT_SECRET_SHA256`

系统首次部署需要通过 `/init` 页面创建管理员，页面要求填写初始化密钥。服务端只保存该密钥的 SHA-256 摘要。

生成摘要（任选一种）：

```bash
# Linux / macOS / Git Bash
printf '%s' '你的初始化密钥明文' | sha256sum

# 跨平台 Node
node -e "console.log(require('crypto').createHash('sha256').update(process.argv[1]).digest('hex'))" "你的初始化密钥明文"
```

把输出的小写十六进制填入 `wrangler.jsonc` 的 `INIT_SECRET_SHA256`（或通过 `npx wrangler secret put INIT_SECRET_SHA256` 设置），重新部署。明文只交给需要初始化管理员的人保管。

### 4.4 本地 `.dev.vars`

`workers/.dev.vars` 已被 `.gitignore` 忽略，仅用于本地 `wrangler dev` / 测试之外的手动调试：

```bash
cd workers
cp .dev.vars.example .dev.vars
```

按模板填入本地用的 `MAIL_KEY`、`MAIL_USERNAME`、`MAIL_PASSWORD`、`MAIL_HOST` 等；本地不打算发信时可以留空，用已存在账号登录或只测不依赖邮件的接口。`.dev.vars` 中的值会覆盖 `wrangler.jsonc` 的同名变量。

### 4.5 邮件发送服务（`email-sender`）对接配置

Worker 的 `src/service/mail-service.js` 会把发信所需参数组装成 JSON 请求，POST 到 `MAIL_API_URL`（默认 `https://esend.zetai.site/email/send`）。完整的服务部署、systemd、HTTPS 反向代理与 `/init` 初始化步骤见 [`docs/deploy-email-server.md`](./deploy-email-server.md)，这里只列出两侧的配置对应关系：

| Worker 配置（`workers/`） | 位置 | 对应 email-sender 侧 |
|---------------------------|------|----------------------|
| `MAIL_API_URL` | `wrangler.jsonc` vars | 服务对外地址 `https://esend.zetai.site/email/send` |
| `MAIL_KEY` | Secret | `/init` 页面设置的发信授权 Key 明文（服务端只存 SHA-256），或 `EMAIL_SEND_KEY_SHA256` 对应明文 |
| `MAIL_USERNAME` | Secret | 发件邮箱账号（SMTP 登录账号，随请求传给服务） |
| `MAIL_PASSWORD` | Secret | 该邮箱的 SMTP 授权码（随请求传给服务） |
| `MAIL_HOST` / `MAIL_PORT` / `MAIL_SSL` / `MAIL_NICKNAME` | `wrangler.jsonc` vars | 单次请求的 SMTP 主机 / 端口 / SSL / 发件人昵称 |

部署顺序建议：

1. 先按 `docs/deploy-email-server.md` 部署并启动 `email-sender`，通过 `curl -s https://esend.zetai.site/email/health` 确认 `status: UP`；
2. 打开 `/init` 页面（推荐 SSH 隧道方式）保存默认发件账号，并设置**发信授权 Key**；
3. 回到 `workers/`，配置 `MAIL_KEY`、`MAIL_USERNAME`、`MAIL_PASSWORD` 三个 Secret 与 `MAIL_API_URL` 等 vars，执行 `npx wrangler deploy`；
4. 用注册页或 `POST /api/email-code` 实测验证码邮件。

注意：

- 发信鉴权只校验请求体里的 `key`：新版 email-sender 已移除 `EMAIL_API_KEY`（`email.api-key`）与 `X-API-Key` 请求头校验，Worker 无需额外配置鉴权头；若旧版服务器的 env 中还残留 `EMAIL_API_KEY`，升级到新版后可直接删除。
- Worker 请求超时为 15 秒；email-sender 的 SMTP 连接过慢会被 Worker 记为失败（502）。

## 5. 本地开发与测试

### 5.1 本地运行

```bash
cd workers
npm run db:local        # 首次或迁移更新后执行，初始化本地 D1
npm run dev             # = wrangler dev，默认 http://localhost:8787
```

本地调试要点：

- 静态资源目录为 `./public`（即 `workers/public`），`run_worker_first: true` 表示静态资源请求也先经过 Worker 的访问策略。
- 首次本地访问 `http://localhost:8787/init` 创建管理员（初始化密钥为本地 `.dev.vars` / `wrangler.jsonc` 中摘要对应的明文）。
- 本地数据保存在 `.wrangler/` 下，需要重置时删除该目录并重新执行 `npm run db:local`。
- 本地预览也可查看 Local Explorer（dev 启动时终端会打印地址）检查 D1 数据与请求日志。

### 5.2 单元测试

```bash
cd workers
npm test                # vitest（当前 34 项，覆盖初始化、注册登录、剪贴板、设备、控制台、下载页等）
# 只跑一次不进入 watch（CI 常用）
npx vitest run
```

测试由 `@cloudflare/vitest-plugin` 提供 Miniflare/D1 运行时，配置见 `vitest.config.mjs`：

- 自动读取 `wrangler.jsonc` 与 `migrations/` 并在 `test/setup.js` 中应用迁移，每个测试文件使用隔离存储。
- 测试环境覆盖 `MAIL_*` 为空（不会真实发信），并设置测试专用 `INIT_SECRET_SHA256`（对应明文 `test-init-key`）。
- 不需要真实的 Cloudflare 账号即可离线运行。

## 6. 部署上线

### 6.1 部署前检查

```bash
cd workers
npm test                         # 单测通过
npx wrangler deploy --dry-run    # 仅打包校验配置与静态资源路径，不实际上传
```

`--dry-run` 应显示读取 `./public`（即 `workers/public`）的静态文件列表且无错误。

### 6.2 部署

```bash
cd workers
npx wrangler deploy
```

成功后会输出 Worker 名称、上传文件数、Version ID 与线上地址。部署内容包含：

- Worker 脚本（`src/index.js` 及其依赖）
- 静态资源 `workers/public/`（通过 `assets.directory = "./public"` 自动上传）
- `vars`、D1 绑定、`routes`、Cron 触发器等配置

如需只部署、不上传静态资源（不常用），仍使用同一命令即可，注意静态资源变更会一并生效。

### 6.3 自定义域名 / 路由

`wrangler.jsonc` 已配置线上自定义域名：

```jsonc
"routes": [
    {
        "pattern": "clipboard.zetai.site",
        "custom_domain": true
    }
]
```

- 使用本项目域名时无需修改；域名 `zetai.site` 需托管在当前 Cloudflare 账号下。
- 部署到自己的域名时，把 `pattern` 改成你的域名（需在同一账号的 zone 下），或删除整个 `routes` 字段改用 `*.workers.dev` 地址。
- 首次绑定自定义域名后，DNS 与证书生效可能需要片刻，直接访问域名确认即可。

### 6.4 部署后验证

```bash
curl -s https://clipboard.zetai.site/api/health
# 期望返回 {"ok":true,"service":"net-clipboard","initialized":false/true,...}

curl -s -o /dev/null -w "%{http_code}\n" https://clipboard.zetai.site/
curl -s -o /dev/null -w "%{http_code}\n" https://clipboard.zetai.site/download
```

- `/api/health` 返回 `initialized: false` 表示尚未创建管理员，进入下一步。
- 页面 `/`、`/console`、`/login`、`/register`、`/reset`、`/init`、`/download` 按访问策略返回；未登录访问受保护页面会跳转登录页。

## 7. 首次初始化管理员

系统未初始化前（不存在管理员账号），只允许访问健康检查、初始化状态和提交初始化接口。

### 7.1 通过网页初始化（推荐）

1. 浏览器打开 `https://clipboard.zetai.site/init`。
2. 填写初始化密钥（明文，与服务端 `INIT_SECRET_SHA256` 对应）、管理员用户名（3~32 位字母/数字/下划线/短横线）和密码（8~128 位）。
3. 提交成功即创建管理员并写入会话 Cookie，之后 `/api/init` 会返回 409「系统已初始化，无法重复执行」。

### 7.2 通过接口初始化

```bash
curl -s -X POST https://clipboard.zetai.site/api/init \
  -H 'Content-Type: application/json' \
  -d '{"username":"admin","password":"YourPassword123","initKey":"你的初始化密钥明文"}'
```

说明：

- 该接口公开（无需登录），但必须提供正确的初始化密钥。
- 仅在系统中还没有管理员时可用，并发请求最多只有一个能成功。
- 默认响应不含 token（浏览器用 Cookie 会话）；请求头带 `X-Client: app` 时响应会额外返回 `token` 字段，供客户端使用。
- 初始化完成后建议保存好管理员密码；若需要再次初始化，只能清空 D1 中的管理员记录（不推荐在线上操作）。

## 8. 更新、发布与回滚

### 8.1 常规更新流程

```bash
cd workers
npm test
npm run db:remote       # 仅当 migrations/ 有新增迁移时需要
npx wrangler deploy
curl -s https://clipboard.zetai.site/api/health
```

若改动涉及下载页或安装包版本：同步更新 `workers/public/html/download.html` 与 `src/honoApp/security.js` 里的 `DOWNLOAD_BASE_*` 常量，以及 `download-site/`（见 `docs/build-web.md`）。

### 8.2 日志与观测

- `wrangler.jsonc` 已开启 `observability.enabled = true` 与 `upload_source_maps = true`，可在 Cloudflare 控制台 Workers → Logs / Traces 查看请求与错误。
- 实时日志：`npx wrangler tail`。
- 定时清理任务执行日志关键字：`scheduled cleanup done` / `scheduled cleanup failed`。

### 8.3 版本与回滚

```bash
npx wrangler deployments list                 # 查看历史部署
npx wrangler rollback                         # 回滚到上一个版本（按提示确认）
npx wrangler rollback <deployment-id>         # 回滚到指定版本
```

注意：回滚只回滚 Worker 代码与静态资源版本，**不会回滚 D1 数据或已应用的迁移**；涉及破坏性数据变更时需另行准备数据修复方案。

## 9. 定时清理任务

`wrangler.jsonc` 配置：

```jsonc
"triggers": {
    "crons": ["0 18 * * SUN"]
}
```

- 触发时间为 UTC 周日 18:00（北京时间周一 02:00）。
- 逻辑位于 `src/service/cleanup-service.js`：删除 7 天前的剪贴板记录、过期会话与过期验证码。
- 本地无法通过 Cron 直接触发，需要验证时可写临时测试或在 `wrangler dev --test-scheduled` 下手动触发 `/__scheduled`（调试用，勿上线暴露逻辑）。

## 10. 下载站（Cloudflare Pages）部署

下载站是独立静态站点 `download-site/`，通过 Pages 项目 `net-clipboard-site` 发布，入口 `_worker.js` 为 Pages 高级模式 Worker（按访问地区替换 `__DOWNLOAD_BASE__`）。

```bash
cd workers
npx wrangler pages project create net-clipboard-site --production-branch=main   # 仅首次
npx wrangler pages deploy ../download-site --project-name=net-clipboard-site --branch=main --commit-dirty=true
```

> Pages 部署命令需在 `workers/` 目录执行（利用该目录已安装的 wrangler）。完整说明见 `docs/build-web.md`。

## 11. 排障

| 现象 | 可能原因 | 处理 |
|------|----------|------|
| 部署报找不到 D1 数据库 | `database_id` 未替换为你账号下的值 | 用 `npx wrangler d1 create net-clipboard-db` 的输出更新 `wrangler.jsonc` |
| 接口报数据库表不存在 / no such table | 线上未应用迁移 | `npm run db:remote` 后重试 |
| 注册/改密返回 503「邮件服务未配置」 | 缺少 `MAIL_*` Secret | 用 `npx wrangler secret put` 配置 `MAIL_KEY`/`MAIL_USERNAME`/`MAIL_PASSWORD`，确认 `MAIL_HOST` 已在 vars 中 |
| 邮件发送失败 502 | 发信服务地址不可达或凭证错误 | 检查 `MAIL_API_URL`、发信服务状态（`curl -s https://esend.zetai.site/email/health`）与 SMTP 凭证，详见 `docs/deploy-email-server.md` |
| 发信服务返回 401「发信密钥 key 不正确」 | Worker `MAIL_KEY` 与 email-sender 的 `/init` 发信授权 Key / `EMAIL_SEND_KEY_SHA256` 不一致 | 按 `docs/deploy-email-server.md` 第 5、6 节重新对齐 Key 并 `wrangler secret put MAIL_KEY` |
| 发信服务返回 503「邮件系统未初始化」 | email-sender 未保存默认发件账号且请求参数不全 | 在 `/init` 保存默认发件账号，或确认 Worker 已配置 `MAIL_USERNAME` / `MAIL_PASSWORD` / `MAIL_HOST` |
| 发信服务连不上 / 超时 | email-sender 未启动、反向代理/证书异常或端口未放通 | `systemctl status email-sender`、`journalctl -u email-sender`，并参考 `docs/deploy-email-server.md` 第 8 节 |
| 访问 `/init` 提示初始化密钥摘要未配置 | `INIT_SECRET_SHA256` 为空 | 按第 4.3 节生成摘要写入 vars 并重新部署 |
| 部署时报静态资源目录不存在 | 不在 `workers/` 目录执行，或 `workers/public` 被移动 | 在 `workers/` 下执行；确认 `workers/public` 存在 |
| 本地测试失败提示 Node 版本过低 | Node.js < 20 | 升级 Node.js 至 20+ |
| 自定义域名访问 522/404 | 域名未托管在 Cloudflare 或路由未生效 | 检查 `routes` 配置与域名 zone 状态 |
| 登录后页面仍跳回登录页 | 浏览器禁用 Cookie 或会话过期（7 天无心跳） | 允许 Cookie / 重新登录；客户端需定期 `/api/heartbeat` |

## 12. 接口速查

| 方法 | 路径 | 鉴权 | 说明 |
|------|------|------|------|
| GET | `/api/health` | 公开 | 健康检查与初始化状态 |
| GET | `/api/init/status` | 公开 | 是否已初始化 |
| POST | `/api/init` | 公开（需初始化密钥） | 创建首个管理员 |
| POST | `/api/email-code` | 公开 | 发送邮箱验证码 |
| POST | `/api/register` | 公开 | 邮箱验证码注册 |
| POST | `/api/login` | 公开 | 登录（网页走 Cookie，客户端可带 `X-Client: app/desktop/linux` 获取 token） |
| POST | `/api/logout` | 公开 | 退出登录 |
| POST | `/api/heartbeat` | 登录 | 会话保活（客户端定期调用） |
| GET | `/api/config` | 公开 | 客户端配置（内容上限、是否允许注册） |
| GET/POST/DELETE | `/api/clipboard` | 登录 | 拉取/推送/清空剪贴板 |
| GET | `/api/clipboard/history` | 登录 | 剪贴板历史 |
| GET | `/api/clipboard/devices` | 登录 | 已登录设备列表 |
| GET | `/api/me` | 登录 | 当前用户信息 |
| POST | `/api/me/password` 等 | 登录 | 修改密码、换绑邮箱等 |
| GET/DELETE | `/api/console/*` | 管理员 | 控制台会话、用户、系统设置管理 |

未登录访问受保护接口返回 401；页面会话有效期为 7 天，由 `/api/heartbeat` 顺延。
