# email-sender

> 项目内完整部署文档（JDK 17、systemd、Nginx/Caddy HTTPS 反向代理、`/init` 初始化、Cloudflare Worker 对接与排障）见仓库根目录 [`docs/deploy-email-server.md`](../../docs/deploy-email-server.md)；`deploy/` 目录提供 systemd 单元与环境变量模板。本文档保留服务本身的接口、参数与错误码说明。

把原来的 `MailUtils` 包成一个 Spring Boot HTTP 服务：一次 POST 请求，传入发件账号 + 收件人 + 内容，即可发信。

- JDK 17、Spring Boot 2.7.18、`com.sun.mail:javax.mail:1.6.2`（保留原始 `javax.mail` 代码）
- 单 jar 运行，无需外部容器
- 支持纯文本 / HTML、抄送、密送、附件、SSL / STARTTLS
- 每次发信强制校验发信密钥（配置里只存 SHA-256，不存明文）

## 目录结构

```
src/main/java/com/example/mailsender/
├─ EmailSenderApplication.java        启动类
├─ controller/EmailController.java    /email/send 等接口
├─ service/MailService.java           参数合并、校验、异常归类
├─ util/MailUtils.java                原始工具类（仅加了一处 per-request config 支持）
├─ dto/                               请求 / 响应 / 宽松的收件人解析
├─ config/                            默认账号配置、发信密钥校验
└─ exception/                         统一错误 JSON
src/main/resources/
└─ application.yml
deploy/
├─ email-sender.service               systemd 单元（Linux 部署）
└─ email-sender.env.example           环境变量模板（端口 / 默认账号 / 发信密钥哈希）
```

## 运行

```bash
java -jar target/email-sender.jar
# 改端口
java -jar target/email-sender.jar --server.port=9090
# Windows 下控制台或重定向日志里中文乱码时，加上编码参数
java -Dfile.encoding=UTF-8 -jar target/email-sender.jar
```

启动后访问 `http://localhost:9999/` 会自动跳转到 `/init` 初始化页面；接口可用 `curl` 或下面的示例验证（`/email/health` 为健康检查）。

## Linux 部署（systemd）

需要一个 JRE 17+，Debian/Ubuntu 上 `apt install openjdk-17-jre-headless`，务必要确认 `/usr/bin/java` 存在（单元文件里用的就是这个路径）。

```bash
# 1. 专用系统用户（无登录权限）
sudo useradd --system --no-create-home --shell /usr/sbin/nologin email-sender

# 2. 程序放到 /opt/email-sender（ProtectHome=true，不要放在 /home 或 /root 下）
sudo mkdir -p /opt/email-sender
sudo cp target/email-sender.jar README.md /opt/email-sender/
sudo chown -R root:root /opt/email-sender
sudo chmod 755 /opt/email-sender && sudo chmod 644 /opt/email-sender/*
# /init.html 保存运行时配置的数据目录，需要服务用户可写
sudo mkdir -p /opt/email-sender/data
sudo chown email-sender:email-sender /opt/email-sender/data
sudo chmod 700 /opt/email-sender/data

# 3. 配置（里面有授权码，权限收到 600）
sudo mkdir -p /etc/email-sender
sudo cp deploy/email-sender.env.example /etc/email-sender/email-sender.env
sudo chmod 600 /etc/email-sender/email-sender.env
sudo vi /etc/email-sender/email-sender.env

# 4. 安装并启动
sudo cp deploy/email-sender.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now email-sender

# 5. 验证
sudo systemctl status email-sender
curl -s http://127.0.0.1:9999/email/health
sudo journalctl -u email-sender -f
```

升级只需替换 jar 再 `sudo systemctl restart email-sender`。

部署要点：

- 端口、默认发件账号、发信密钥哈希全部写在 `/etc/email-sender/email-sender.env`，环境变量名用大写下划线（`SERVER_PORT`、`MAIL_DEFAULT_HOST`、`EMAIL_SEND_KEY_SHA256`）。
- 新版本已移除 `EMAIL_API_KEY`（`email.api-key`）与 `X-API-Key` 请求头校验，旧 env 中残留的该配置可直接删除。
- 单元文件做了加固（`ProtectSystem=strict`、`PrivateTmp=true`、`NoNewPrivileges`、空 capability 集），程序目录只读即可运行；附件临时文件写在私有 `/tmp`。
- JSON 里的 `attachments` 是服务器本地路径，该路径必须对 `email-sender` 用户可读。
- 只想本机访问时在 env 里加 `SERVER_ADDRESS=127.0.0.1`（对应 `server.address`），再配合防火墙只放通必要来源。
- 端口低于 1024 需要额外授予 `CAP_NET_BIND_SERVICE`，建议直接用 9999 之类的高端口 + 反代。
- 中文日志已由 `-Dfile.encoding=UTF-8` 处理，`journalctl` 里不会乱码。
- 修改单元文件后记得 `systemctl daemon-reload`；单元的语法检查在 Linux 上执行 `systemd-analyze verify /etc/systemd/system/email-sender.service`。

### 启动失败排查

看 `systemctl status email-sender` 里 `ExecStart=` 那行的 `(code=exited, status=xxx/YYY)`：

| status | 含义 | 处理 |
| --- | --- | --- |
| 217/USER | `User=` 指定的账号不存在，进程还没跑起来 | `useradd --system --no-create-home --shell /usr/sbin/nologin email-sender` |
| 200/CHDIR | `WorkingDirectory=` 目录不存在 | 建目录，或改成实际路径（如 `/app/EmailSender`） |
| 203/EXEC | jar 或 java 路径不对、没有可执行/读取权限 | 核对 `ExecStart` 两个绝对路径，`chmod 755` 目录、`chmod 644` jar |
| 1/FAILURE | Java 进程启动了但自己退出 | `journalctl -u email-sender -n 80 --no-pager` 看堆栈 |

改完单元文件或新建账号后执行 `sudo systemctl daemon-reload && sudo systemctl restart email-sender`；账号是即时生效的，不需要 reload。

## 接口

### 1) POST /email/send （JSON，推荐）

```bash
curl -X POST http://localhost:9999/email/send \
  -H "Content-Type: application/json" \
  -d '{
    "key": "你的发信密钥",
    "username": "someone@qq.com",
    "password": "你的授权码",
    "host": "smtp.qq.com",
    "port": "465",
    "ssl": true,
    "nickname": "通知小助手",
    "to": ["a@example.com", "b@example.com"],
    "cc": "c@example.com",
    "bcc": ["d@example.com"],
    "subject": "测试邮件",
    "content": "<h3>你好</h3><p>来自 email-sender</p>",
    "html": true,
    "attachments": ["D:/tmp/report.pdf"]
  }'
```

成功：

```json
{
  "success": true,
  "message": "发送成功",
  "subject": "测试邮件",
  "to": ["a@example.com", "b@example.com"],
  "cc": ["c@example.com"],
  "bcc": ["d@example.com"],
  "host": "smtp.qq.com",
  "port": "465",
  "costMs": 1284
}
```

失败（HTTP 状态同时为 4xx/5xx）：

```json
{
  "success": false,
  "code": 401,
  "message": "发信密钥 key 不正确",
  "timestamp": "2026-11-29T10:12:33.123"
}
```

### 2) POST /email/send/form （表单 / URL 参数）

```bash
curl -X POST http://localhost:9999/email/send/form \
  -d "key=你的发信密钥" \
  -d "username=someone@163.com" \
  -d "password=授权码" \
  -d "host=smtp.163.com" \
  -d "port=465" -d "ssl=true" \
  -d "to=a@example.com,b@example.com" \
  -d "subject=表单测试" \
  -d "content=纯文本内容"
```

多个收件人用逗号 / 分号 / 空格分隔；`html=true` 或 `type=html` 表示正文是 HTML。

### 3) POST /email/send/files （multipart，带上传附件）

```bash
curl -X POST http://localhost:9999/email/send/files \
  -F "key=你的发信密钥" \
  -F "username=someone@qq.com" \
  -F "password=授权码" \
  -F "host=smtp.qq.com" -F "port=465" -F "ssl=true" \
  -F "to=a@example.com" \
  -F "subject=带附件的邮件" \
  -F "content=见附件" \
  -F "files=@D:/tmp/report.pdf" \
  -F "files=@D:/tmp/logo.png"
```

上传的附件会先落到系统临时目录，发送完成后立即删除。单文件上限 25MB、总请求 30MB（`application.yml` 可调）。

### 4) GET /email/health

```json
{ "status": "UP", "defaultMailConfigured": false, "sendKeyConfigured": true }
```

## 初始化页面 /init

启动后访问根路径 `http://localhost:9999/` 会自动跳转到 `/init`（`/init.html` 同样可用），可在页面上设置并随时修改：

- 默认发信地址（发件邮箱）
- 默认发信服务器（SMTP 地址、端口、SSL / STARTTLS）
- 默认发信昵称
- 授权码（邮箱密码/授权码，不回显；留空表示保持不变）
- 发信授权 Key（调用发信接口时的 `key` 字段；后端用 SHA-256 计算哈希后存入 SQLite，不保存明文、不回显）

配置保存到 SQLite 数据库（`email.db-path`，默认 `./data/email-sender.db`，表 `mail_config`），**立即生效、无需重启**；
优先级为：单次请求参数 > `/init.html` 运行时配置 > `application.yml` 默认值。页面还提供「测试 SMTP 连接」按钮。
相关接口：`GET /api/init`（读取脱敏配置）、`POST /api/init`（保存）、`POST /api/init/test-smtp`（测试连接）。

未完成初始化时调用任何发信接口都会返回 HTTP 503：`邮件系统未初始化，请先访问 /init 完成初始化配置`。

## 发信密钥（必填）

每次发信都必须带 `key` 参数，否则直接 401，不会去连 SMTP。密钥本身**不以明文存储**：默认没有内置密钥，推荐打开 `/init.html` 设置「发信授权 Key」，后端计算 SHA-256 后存入 SQLite；也可以在 `application.yml` 或环境变量 `EMAIL_SEND_KEY_SHA256` 里直接配置哈希（运行时 SQLite 配置优先）。

```yaml
email:
  # 64 位小写十六进制；留空时必须通过 /init.html 设置
  send-key-sha256: ""
```

生成/替换密钥：

```bash
printf '%s' '你的新密钥' | sha256sum        # 注意不能带换行，用 printf 而不是 echo
# 取第一列 64 位十六进制填到 email.send-key-sha256，重启服务生效
```

要点：

- 三个发信接口都要 `key`：JSON 字段 `key`、表单参数 `key`、multipart 字段 `key`（与 `files` 同级）。
- 只支持请求参数传入，不接受 Header；`/email/health` 不需要密钥。
- 密钥缺失、错误，或服务端没配哈希（`sendKeyConfigured=false`），统一返回 401。
- 想换密钥只需改哈希并重启；明文请通过你自己的渠道分发给调用方，别写进仓库。
- 新版本已移除可选的 `email.api-key`（`EMAIL_API_KEY` / `X-API-Key` 请求头）配置，发信鉴权只看请求参数 `key`。

## 参数说明

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| key | 是 | 发信密钥明文，服务端比对 SHA-256 |
| username | 是 | 发件人邮箱，同时是 SMTP 登录账号 |
| password | 是 | 密码或**授权码**（QQ/163 必须用授权码） |
| host | 是 | SMTP 服务器，如 `smtp.qq.com` |
| port | 否 | 不传则按 ssl/tls 推断：ssl→465、tls→587、否则 25 |
| ssl | 否 | 465 端口填 true |
| tls | 否 | 587 端口填 true（STARTTLS） |
| nickname | 否 | 发件人显示名，不传用邮箱 |
| to | 是 | 收件人，数组或逗号分隔字符串 |
| cc / bcc | 否 | 抄送 / 密送 |
| subject | 否 | 主题 |
| content | 否 | 正文，支持 HTML |
| html | 否 | 正文是否为 HTML，默认 false |
| attachments | 否 | 服务器本地绝对路径，仅 `/email/send` 用 |

`username / password / host / port / ssl / tls / nickname` 都可以省略，改由 `application.yml` 的 `mail.default.*` 提供（适合固定发件账号的场景）：

```yaml
mail:
  default:
    host: smtp.qq.com
    port: 465
    username: someone@qq.com
    password: 授权码
    nickname: 通知小助手
    ssl: true
```

## 常见邮箱服务器

| 邮箱 | host | port | 加密 |
| --- | --- | --- | --- |
| QQ 邮箱 | smtp.qq.com | 465 | ssl=true |
| 163 邮箱 | smtp.163.com | 465 | ssl=true |
| 126 邮箱 | smtp.126.com | 465 | ssl=true |
| 腾讯企业邮 | smtp.exmail.qq.com | 465 | ssl=true |
| 阿里企业邮 | smtp.qiye.aliyun.com | 465 | ssl=true |
| Gmail | smtp.gmail.com | 587 | tls=true |

## 错误码

| code | 含义 |
| --- | --- |
| 400 | 参数缺失 / 邮箱格式错误 / 附件不存在 / JSON 不合法 |
| 401 | 发信密钥缺失或错误；或发件账号/授权码错误（`AuthenticationFailedException`） |
| 413 | 上传附件超限 |
| 502 | 连接或投递失败：域名解析失败、端口不通、SSL 与端口不匹配、被服务器拒收 |

## 安全提醒

**这个接口本质上是"传入任意账号即可发信"的通道，绝不能裸奔在公网。** 部署建议：

1. 务必通过 `/init.html` 或 `email.send-key-sha256` 配置发信授权 Key（默认无内置密钥，未配置时所有发信请求返回 401），发信必须带正确的 `key`；更换密钥会重新计算哈希；
2. 只在可信内网 / 本机监听，必要时把 `server.address` 设为 `127.0.0.1`，并由反向代理限制来源或增加速率限制；
4. 出问题时先看日志：日志里只打印 host / 发件人 / 收件人 / 主题，不打印密码和密钥。

## 与原始 MailUtils 的差异

只加了一处向后兼容的扩展：`MailUtils.builder().config(cfg)` 可以给单次发送指定配置，不再依赖全局 `MailUtils.init(...)`。因为 HTTP 服务要支持每个请求用不同发件账号，全局配置会串号。原始 API（`init` / `sendText` / `sendHtml` / 全局 `builder()`）行为不变。
