# 邮件发送服务（email-sender）部署文档

本文档说明如何部署 ZETAI 剪切板的邮件发送服务 `email-sender`（`workers/email-server/`），以及如何与 Cloudflare Worker 对接、初始化、验证、升级和排障。

该服务把原来的 `MailUtils` 封装成一个 Spring Boot HTTP 服务：Worker 通过一次 POST 请求传入发信账号、收件人与正文，服务端连接 SMTP 完成投递。注册、找回密码等接口的邮箱验证码都依赖它。

## 1. 架构与调用链

```
浏览器 / 客户端
   │  POST /api/email-code（请求验证码）
   ▼
Cloudflare Worker（clipboard.zetai.site）
   │  POST {MAIL_API_URL}  （默认 https://esend.zetai.site/email/send）
   │  JSON：key + username + password + host + port + ssl + to + subject + content(html)
   ▼
email-sender（JDK 17 + Spring Boot 2.7.18 单 jar，端口 9999）
   │  SMTP（SSL/STARTTLS）
   ▼
发信邮箱（默认 smtp.163.com:465） → 收件人
```

部署产物与文件：

| 文件 | 说明 |
|------|------|
| `workers/email-server/email-sender.jar` | Spring Boot 可执行 jar（约 34 MB，构建产物，`.gitignore` 已忽略） |
| `workers/email-server/deploy/email-sender.service` | systemd 单元模板 |
| `workers/email-server/deploy/email-sender.env.example` | 环境变量模板 |
| `workers/email-server/README.md` | 服务接口、参数、错误码等完整说明（本文档的参考来源） |
| `workers/email-server/SendEmail.md` | 发信接口调用示例 |

该服务**不带登录体系**，本质上是“传入任意发信账号即可发信”的通道，必须配合发信授权 Key、内网/反向代理和访问控制使用，切勿裸奔在公网（见第 9 节）。

## 2. 前置条件

| 项目 | 要求 |
|------|------|
| 操作系统 | Linux（下文以 Debian/Ubuntu 为例；Windows 可直接 `java -jar` 运行，见 `workers/email-server/README.md`） |
| Java | JRE 17 或更高（jar 字节码为 Java 17，`apt install openjdk-17-jre-headless`），确认 `/usr/bin/java` 存在 |
| 域名 | 一个解析到该服务器的域名（项目使用 `esend.zetai.site`，托管在 Cloudflare） |
| 反向代理 | Nginx 或 Caddy，用于提供 HTTPS 并转发到 `127.0.0.1:9999` |
| 发信邮箱 | 支持 SMTP 的邮箱及**授权码**（QQ/163 必须用授权码，不是登录密码） |
| 项目文件 | `workers/email-server/` 下的 jar、`deploy/` 模板与 README |

端口与访问约定：

- email-sender 监听 `127.0.0.1:9999`（仅本机回环），由同机反向代理对外暴露 `https://esend.zetai.site`。
- 防火墙只需放通 `80/443`（以及 SSH），**不要**对公网开放 `9999`。

## 3. 部署 email-sender（systemd）

以下命令在目标服务器上以 `root`（或 `sudo`）执行。先把 `workers/email-server/` 下的文件上传到服务器，例如 `/root/email-server/`。

### 3.1 安装 JRE 17

```bash
sudo apt update
sudo apt install -y openjdk-17-jre-headless
/usr/bin/java -version        # 应显示 17.x
```

### 3.2 创建服务用户与程序目录

```bash
# 无登录权限的专用系统用户
sudo useradd --system --no-create-home --shell /usr/sbin/nologin email-sender

# 程序目录（ProtectHome=true，不要放在 /home 或 /root 下）
sudo mkdir -p /opt/email-sender
sudo cp email-sender.jar README.md /opt/email-sender/
sudo chown -R root:root /opt/email-sender
sudo chmod 755 /opt/email-sender
sudo chmod 644 /opt/email-sender/*

# /init 页面保存运行时配置的 SQLite 数据目录，需要服务用户可写
sudo mkdir -p /opt/email-sender/data
sudo chown email-sender:email-sender /opt/email-sender/data
sudo chmod 700 /opt/email-sender/data
```

### 3.3 配置环境变量

```bash
sudo mkdir -p /etc/email-sender
sudo cp email-server/deploy/email-sender.env.example /etc/email-sender/email-sender.env
sudo chmod 600 /etc/email-sender/email-sender.env
sudo vi /etc/email-sender/email-sender.env
```

模板中默认已写好：

```ini
SERVER_ADDRESS=127.0.0.1
SERVER_PORT=9999
EMAIL_DB_PATH=/opt/email-sender/data/email-sender.db
```

其余默认发件账号（`MAIL_DEFAULT_*`）、发信授权 Key 哈希（`EMAIL_SEND_KEY_SHA256`）可以留空，稍后在 `/init` 页面设置；也可以直接在 env 里配置，二者同时存在时 **SQLite 运行时配置优先**。

> 环境变量名全部为大写下划线，Spring Boot 自动映射：`SERVER_PORT` → `server.port`、`MAIL_DEFAULT_HOST` → `mail.default.host`、`EMAIL_DB_PATH` → `email.db-path`、`EMAIL_SEND_KEY_SHA256` → `email.send-key-sha256`。

> **`EMAIL_API_KEY` / `email.api-key` 已在新版本中移除**：发信鉴权只保留请求参数 `key`（对照 `EMAIL_SEND_KEY_SHA256` 或 `/init` 中设置的哈希），不再支持 `X-API-Key` 请求头。旧环境变量文件中如残留 `EMAIL_API_KEY`，直接删除或留空即可，新版本会忽略它且不再影响发信。

### 3.4 安装并启动服务

```bash
sudo cp email-server/deploy/email-sender.service /etc/systemd/system/
sudo systemd-analyze verify /etc/systemd/system/email-sender.service   # 语法检查（可选）
sudo systemctl daemon-reload
sudo systemctl enable --now email-sender

sudo systemctl status email-sender --no-pager
```

单元做了加固：程序目录只读（`ProtectSystem=strict`）、仅 `/opt/email-sender/data` 可写（`ReadWritePaths`）、私有 `/tmp`（`PrivateTmp=true`，附件临时文件写入此处并在发送后删除）、无特权 capability（`CapabilityBoundingSet=`）、`NoNewPrivileges=true`。

### 3.5 本机验证

```bash
curl -s http://127.0.0.1:9999/email/health
# 期望：{"status":"UP","defaultMailConfigured":false,"sendKeyConfigured":false/true}
```

- 服务启动后终端会打印本机初始化页面地址（形如 `http://localhost:9999/init`）。
- `defaultMailConfigured` 表示是否配置了默认发件账号；`sendKeyConfigured` 表示是否配置了发信授权 Key 哈希。二者在完成第 5 节初始化后会变为 `true`。

## 4. 反向代理与 HTTPS

对外只暴露 443，`email-sender` 本身不处理证书。域名 DNS 记录指向本服务器；由于项目域名托管在 Cloudflare 且开启了代理（橙云），推荐使用 **Cloudflare Origin Certificate** 或 Let's Encrypt，并把 Cloudflare 的 SSL/TLS 模式设为 **Full (strict)**。

### 4.1 Nginx 示例

```nginx
# /etc/nginx/conf.d/esend.zetai.site.conf
server {
    listen 80;
    listen [::]:80;
    server_name esend.zetai.site;
    return 301 https://$host$request_uri;
}

server {
    listen 443 ssl http2;
    listen [::]:443 ssl http2;
    server_name esend.zetai.site;

    # Cloudflare Origin Certificate（15 年有效期）或 Let's Encrypt 证书
    ssl_certificate     /etc/nginx/ssl/esend.zetai.site.pem;
    ssl_certificate_key /etc/nginx/ssl/esend.zetai.site.key;
    ssl_protocols       TLSv1.2 TLSv1.3;

    # 略大于应用层 30MB 的 multipart 上限，避免大附件被反代拦截
    client_max_body_size 32m;

    location / {
        proxy_pass http://127.0.0.1:9999;
        proxy_http_version 1.1;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        proxy_set_header X-Forwarded-Proto $scheme;
        proxy_read_timeout 30s;
    }
}
```

```bash
sudo nginx -t && sudo systemctl reload nginx
sudo ufw allow 80/tcp && sudo ufw allow 443/tcp     # 如启用 ufw
sudo ufw deny 9999/tcp                              # 确认 9999 不对公网开放
```

Cloudflare Origin Certificate 生成：Cloudflare 控制台 → SSL/TLS → Origin Server → Create Certificate，保存证书与私钥为上述两个文件（`chmod 600` 私钥），并把该域名的 SSL/TLS 模式设为 Full (strict)。

使用 Let's Encrypt 时，若域名开启了 Cloudflare 代理，`certbot --nginx` 的 HTTP-01 验证可能失败，可临时关闭橙云或改用 DNS-01 验证：

```bash
sudo apt install -y certbot python3-certbot-nginx
sudo certbot --nginx -d esend.zetai.site --deploy-hook "systemctl reload nginx"
```

### 4.2 Caddy 备选

```caddyfile
esend.zetai.site {
    reverse_proxy 127.0.0.1:9999
    request_body {
        max_size 32MB
    }
}
```

Caddy 会自动申请 HTTPS 证书（域名未开 Cloudflare 代理时最省事；开启代理时需改用 DNS 挑战或安装 Cloudflare Origin Certificate）。

### 4.3 验证 HTTPS

```bash
curl -s -o /dev/null -w "%{http_code}\n" https://esend.zetai.site/email/health
curl -s https://esend.zetai.site/email/health
```

返回 200 且 `status` 为 `UP` 即可。

## 5. 首次初始化（`/init` 页面）

服务启动后访问根路径会自动跳转到 `/init`，可在页面上随时修改运行时配置：

1. 默认发信地址（发件邮箱，如 `your-account@163.com`）
2. 默认发信服务器（SMTP 地址、端口、SSL / STARTTLS）
3. 默认发信昵称（如 `ZETAI剪切板`）
4. 授权码（邮箱密码/授权码，不回显；留空表示保持不变）
5. 发信授权 Key（调用发信接口时 JSON/表单里的 `key` 字段；后端计算 SHA-256 后存入 SQLite，不保存明文、不回显）
6. 可点击「测试 SMTP 连接」验证账号可用

**推荐访问方式（不把 `/init` 暴露到公网）**：在本地建 SSH 隧道后访问本机地址：

```bash
ssh -L 9999:127.0.0.1:9999 <用户>@<服务器IP>
# 然后浏览器打开 http://127.0.0.1:9999/init
```

如果确实需要通过域名访问，请在反向代理或 Cloudflare 访问策略中限制 `/init`、`/api/init`、`/api/init/test-smtp` 仅允许可信来源（如办公 IP）。

- 保存位置：SQLite 数据库 `EMAIL_DB_PATH`（默认 `/opt/email-sender/data/email-sender.db`，表 `mail_config`），**立即生效、无需重启**。
- 配置优先级：**单次请求参数 > `/init` 运行时配置 > `application.yml` / 环境变量默认值**。
- 初始化相关接口：`GET /api/init`（读取脱敏配置）、`POST /api/init`（保存）、`POST /api/init/test-smtp`（测试 SMTP 连接）。
- 未配置默认发件账号且请求里也没带全 `username/password/host` 时，调用发信接口返回 HTTP 503「邮件系统未初始化，请先访问 /init 完成初始化配置」。
- 发信授权 Key 也可以通过 env `EMAIL_SEND_KEY_SHA256`（`printf '%s' '你的密钥' | sha256sum` 生成 64 位小写十六进制）配置；但 SQLite 中 `/init` 设置的 Key 优先生效。

> 记录下在 `/init` 里设置的**发信授权 Key 明文**，下一步配置 Worker 的 `MAIL_KEY` 时要用到，二者必须一致。

## 6. 与 Cloudflare Worker 对接

Worker 通过 `MAIL_API_URL` 调用 email-sender，请求体传入 `key` 以及发件账号；凭证全部来自 Worker 的 vars / Secret（详见 `docs/deploy-workers.md` 第 4 节）：

| Worker 配置 | 类型 | 示例 / 对应值 |
|-------------|------|---------------|
| `MAIL_API_URL` | `wrangler.jsonc` vars | `https://esend.zetai.site/email/send` |
| `MAIL_HOST` | `wrangler.jsonc` vars | `smtp.163.com` |
| `MAIL_PORT` | `wrangler.jsonc` vars | `465` |
| `MAIL_SSL` | `wrangler.jsonc` vars | `true` |
| `MAIL_NICKNAME` | `wrangler.jsonc` vars | `ZETAI剪切板` |
| `MAIL_KEY` | Secret | `/init` 中设置的**发信授权 Key 明文**（比对服务端 SHA-256） |
| `MAIL_USERNAME` | Secret | 发件邮箱账号，如 `your-account@163.com` |
| `MAIL_PASSWORD` | Secret | 该邮箱的 SMTP 授权码 |

设置并重新部署：

```bash
cd workers
npx wrangler secret put MAIL_KEY
npx wrangler secret put MAIL_USERNAME
npx wrangler secret put MAIL_PASSWORD
npx wrangler deploy
```

说明：

- Worker 每次发信都会把 `username/password/host/port/ssl/nickname` 一并传给 email-sender，因此 email-sender 不配置默认发件账号也能工作；第 5 节的默认账号主要用于直接调用 email-sender 接口的调试场景。
- 若更换发信授权 Key：在 `/init` 修改（或更新 `EMAIL_SEND_KEY_SHA256` 并重启），然后重新 `npx wrangler secret put MAIL_KEY`。
- Worker 对发信请求设置了 15 秒超时，email-sender 连接/投递过慢会被 Worker 判为失败（502）。

### 端到端验证

1. 浏览器打开 `https://clipboard.zetai.site/register`，输入邮箱获取验证码；
2. 或直接调用接口：

```bash
curl -s -X POST https://clipboard.zetai.site/api/email-code \
  -H 'Content-Type: application/json' \
  -d '{"email":"你的测试邮箱@example.com"}'
```

3. 收到验证码邮件表示链路正常；未收到时按顺序排查：Worker 日志（`npx wrangler tail`）→ `curl https://esend.zetai.site/email/health` → `sudo journalctl -u email-sender -n 100`。

## 7. 升级、备份与回滚

### 7.1 升级

```bash
# 1. 备份运行时配置库（含授权码与发信密钥哈希）
sudo -u email-sender sqlite3 /opt/email-sender/data/email-sender.db \
  ".backup '/root/email-sender-$(date +%F).db'"
# 若服务器没有 sqlite3 命令，可停服务后复制该文件

# 2. 替换 jar
sudo cp email-sender.jar /opt/email-sender/email-sender.jar
sudo chown root:root /opt/email-sender/email-sender.jar
sudo chmod 644 /opt/email-sender/email-sender.jar

# 3. 重启并验证
sudo systemctl restart email-sender
sudo systemctl status email-sender --no-pager
curl -s http://127.0.0.1:9999/email/health
```

升级无需重新初始化：SQLite 数据目录与 `/etc/email-sender/email-sender.env` 保持不变即可。

> **从旧版本升级（移除 `EMAIL_API_KEY`）**：新版本已删除 `email.api-key` 与 `X-API-Key` 校验。替换 jar 重启后，顺手编辑 `/etc/email-sender/email-sender.env` 删掉 `EMAIL_API_KEY` 一行（保留其余配置）；用 `curl -s http://127.0.0.1:9999/email/health` 确认 `status: UP`、`sendKeyConfigured: true`，再按第 6 节实测一次验证码邮件。

### 7.2 回滚

保留上一版 jar（如 `email-sender.jar.bak`），替换回去后 `systemctl restart email-sender`；若新版本改动了 SQLite 表结构，再恢复 7.1 中的备份文件（停服务 → 覆盖 `email-sender.db` → 改回属主 `email-sender` → 启动）。

## 8. 日常运维与排障

### 8.1 常用命令

```bash
sudo systemctl status email-sender                 # 运行状态
sudo journalctl -u email-sender -n 100 --no-pager  # 最近日志（日志不打印密码与密钥）
sudo journalctl -u email-sender -f                 # 实时日志
sudo systemctl restart email-sender                # 改 env 后需要重启；/init 修改无需重启
curl -s http://127.0.0.1:9999/email/health         # 健康检查
```

日志中只打印 host、发件人、收件人、主题，不打印密码和密钥。

### 8.2 启动失败排查

看 `systemctl status email-sender` 里 `ExecStart=` 行的 `(code=exited, status=xxx/YYY)`：

| status | 含义 | 处理 |
|--------|------|------|
| 217/USER | `User=` 指定的账号不存在 | `useradd --system --no-create-home --shell /usr/sbin/nologin email-sender` |
| 200/CHDIR | `WorkingDirectory=` 目录不存在 | 创建 `/opt/email-sender`，或修改单元中的路径 |
| 203/EXEC | jar 或 java 路径不对/无权限 | 核对 `/usr/bin/java` 与 `/opt/email-sender/email-sender.jar`；`chmod 755` 目录、`chmod 644` jar |
| 1/FAILURE | Java 进程启动后自行退出 | `journalctl -u email-sender -n 80 --no-pager` 看堆栈（常见：端口被占用、SQLite 路径不可写） |

改完单元文件后执行 `sudo systemctl daemon-reload && sudo systemctl restart email-sender`。

### 8.3 常见问题

| 现象 | 可能原因 | 处理 |
|------|----------|------|
| 服务正常运行，但远程 `curl http://服务器IP:9999/email/health` 不通 | 已绑定 `127.0.0.1`，这是预期行为 | 走 443 反向代理，或用 SSH 隧道访问 |
| `systemctl status` 显示 `couldn't find executable` / `Failed to set up mount namespacing` | 单元加固项在该虚拟化环境（如部分 LXC/OpenVZ）不受支持 | 移除 `ProtectSystem=strict`、`ReadWritePaths` 等加固行后 `daemon-reload` 重试 |
| 发信返回 503「邮件系统未初始化」 | 未配置默认发件账号，且请求未带全 `username/password/host` | 在 `/init` 保存默认发件账号，或让调用方传全参数 |
| 发信返回 401「发信密钥 key 不正确」 | Worker 的 `MAIL_KEY` 与 email-sender 的 Key 不一致；或 `sendKeyConfigured=false` | 重新在 `/init` 设置 Key 并同步 `wrangler secret put MAIL_KEY`；或核对 `EMAIL_SEND_KEY_SHA256` |
| 502 连接或投递失败 | SMTP 主机/端口/加密方式不匹配、授权码错误、服务器封禁 25 端口、DNS 失败 | 核对下方常见邮箱表；优先使用 465 + `ssl=true`；检查服务器出站 465/587 是否放行 |
| 413 上传附件超限 | 超过单文件 25MB / 总请求 30MB | 调整 `application.yml` 的 multipart 限制（需重新构建 jar）；或压缩附件 |
| `/init` 保存后 `journalctl` 报数据库只读/无法打开 | `EMAIL_DB_PATH` 目录对 `email-sender` 用户不可写 | `chown -R email-sender:email-sender /opt/email-sender/data`、`chmod 700` |
| 经域名访问 `/init` 返回 404 | 反向代理只放通了 `/email/` 等路径，或版本较旧 | 检查 Nginx `location` 配置；或使用 SSH 隧道访问本机 9999 |
| 初始化页面能打开但发信仍 503 | 页面未点保存，或 SQLite 路径在重启后变了 | 确认 `/init` 保存成功、`EMAIL_DB_PATH` 在 env 中为固定绝对路径 |
| 通过 Cloudflare 访问报 524 / 502 | 源站未监听、证书与 SSL 模式不匹配（Full strict 需要有效源站证书） | 检查反代与证书；Cloudflare SSL/TLS 使用 Full (strict) 且安装 Origin Certificate |

常见邮箱服务器：

| 邮箱 | host | port | 加密 |
|------|------|------|------|
| QQ 邮箱 | smtp.qq.com | 465 | `ssl=true` |
| 163 邮箱 | smtp.163.com | 465 | `ssl=true` |
| 126 邮箱 | smtp.126.com | 465 | `ssl=true` |
| 腾讯企业邮 | smtp.exmail.qq.com | 465 | `ssl=true` |
| 阿里企业邮 | smtp.qiye.aliyun.com | 465 | `ssl=true` |
| Gmail | smtp.gmail.com | 587 | `tls=true` |

### 8.4 手工发信测试

```bash
curl -s -X POST http://127.0.0.1:9999/email/send \
  -H 'Content-Type: application/json' \
  -d '{
    "key": "你的发信授权Key明文",
    "username": "your-account@163.com",
    "password": "你的SMTP授权码",
    "host": "smtp.163.com",
    "port": "465",
    "ssl": true,
    "nickname": "ZETAI剪切板",
    "to": ["receiver@example.com"],
    "subject": "email-sender 测试",
    "content": "这是一封测试邮件"
  }'
```

更多接口（表单 `/email/send/form`、multipart 附件 `/email/send/files`）与参数说明见 `workers/email-server/README.md` 和 `workers/email-server/SendEmail.md`。

## 9. 安全注意事项

1. **必须配置发信授权 Key**：在 `/init` 页面设置（推荐）或 `EMAIL_SEND_KEY_SHA256`；默认无内置密钥，未配置时所有发信请求返回 401。明文只分发给 Worker（`MAIL_KEY`）等调用方，不写进仓库、不写进文档。
2. **限制 `/init` 与 `/api/init`**：只通过 SSH 隧道或可信来源访问，避免任何人都能重置默认发件账号与授权 Key。
3. **不裸奔 9999**：服务默认只监听 `127.0.0.1`，由同机反向代理对外提供 HTTPS；防火墙只放行 80/443。
4. **权限最小化**：jar/程序目录 root 只读，配置 `/etc/email-sender/email-sender.env` 权限 600，数据目录 700 属主 `email-sender`。
5. **防止滥用**：该接口可代任意账号发信，公开后容易被当作发信通道；除发信授权 Key 外，建议在反向代理/Cloudflare 侧限制来源（Worker 出口）或增加速率限制，并定期查看日志。
6. **不泄露敏感文件**：`/etc/email-sender/email-sender.env` 与 `/opt/email-sender/data/email-sender.db`（含邮箱授权码、发信密钥哈希）不要放入仓库或随备份公开；备份文件同样按 600 权限保存。
