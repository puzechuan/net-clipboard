# 网页端与下载站说明

网页部分分为两个独立部署目标：

| 目录 | 类型 | 部署位置 | 用途 |
|------|------|----------|------|
| `workers/public/` | 纯静态资源（无构建步骤） | 随 Worker 一起部署（`workers/wrangler.jsonc` 的 `assets.directory = "./public"`） | 登录、注册、初始化、剪贴板主页、控制台、下载页 |
| `download-site/` | 独立静态站 + Pages 高级模式 Worker（`_worker.js`） | Cloudflare Pages 项目 `net-clipboard-site` | 面向访客的产品下载站 |

两者都不需要打包工具（无 webpack/vite 前端构建），修改后直接部署即可。

## 一、网页用户端 `workers/public/`

### 目录结构

```
workers/public/
├── html/        # 页面：index/console/login/register/reset/init/download
├── js/          # 页面脚本：index/console/login/register/reset/init/auth-common/heartbeat/user-menu
├── css/         # 样式：styles/clipboard/console/download
├── api/         # 前端 API 模块：request/user-api/clipboard-api/console-api/config-api/device-id
└── img/         # 图片资源
```

### 页面路由与访问策略

页面通过 `workers/src/honoApp/security.js` 中的 `PAGE_ASSETS` 映射为友好路径，并由访问策略控制登录要求：

| 路径 | 实际文件 | 是否需登录 |
|------|----------|------------|
| `/`、`/index.html` | `/html/index.html` | 需要 |
| `/console`、`/console.html` | `/html/console.html` | 需要（管理员页面） |
| `/login`、`/login.html` | `/html/login.html` | 公开（已登录会跳转主页） |
| `/register`、`/register.html` | `/html/register.html` | 公开 |
| `/reset`、`/reset.html` | `/html/reset.html` | 公开 |
| `/init`、`/init.html` | `/html/init.html` | 公开（仅未初始化时使用） |
| `/download`、`/download.html` | `/html/download.html` | 公开 |

静态资源白名单（`PUBLIC_ASSET_ROUTES`）只放行 `html/`、`js/`、`css/`、`api/*.js`、`img/` 下的合法文件名，其余静态资源路径一律不放行。新增页面或资源时需同步检查该白名单规则。

### 修改与本地预览

1. 直接编辑 `workers/public/` 下对应文件。
2. 在 `workers/` 目录启动本地服务预览：

```bash
cd workers
npm run db:local
npm run dev        # http://localhost:8787
```

3. 页面通过相对路径调用 `/api/*` 与 `api/*.js` 模块；前端脚本使用 `fetch` 请求接口，浏览器端登录依赖 HttpOnly Cookie（`nc_session`）。

### 部署

网页用户端不需要单独部署命令，直接随 Worker 一起发布：

```bash
cd workers
npm test
npx wrangler deploy
```

Worker 会重新上传 `./public`（即 `workers/public`）下的全部静态文件，并应用访问策略。

### 修改下载链接

`workers/public/html/download.html` 中的下载地址使用占位符 `__DOWNLOAD_BASE__`，Worker 在返回页面时按访问地区替换：

- 中国大陆：`https://gitee.com/kiopu/net-clipboard/releases/download/v1.0.0`
- 其他地区：`https://github.com/puzechuan/net-clipboard/releases/download/v1.0.0`

对应常量位于 `workers/src/honoApp/security.js` 的 `DOWNLOAD_BASE_GITEE` / `DOWNLOAD_BASE_GITHUB`。发新版本时同时更新这两个常量与下载页中的文件大小文案。

## 二、下载站 `download-site/`

### 目录结构

```
download-site/
├── index.html      # 首页（参考 UU 远程官网版式的产品下载站）
├── css/site.css    # 样式
├── js/site.js      # 交互（导航折叠、滚动显现、设备识别按钮、复制命令）
├── assets/         # 图标等
├── robots.txt
└── _worker.js      # Pages 高级模式 Worker：按地区替换 __DOWNLOAD_BASE__
```

`_worker.js` 逻辑：

1. 先通过 `env.ASSETS.fetch(request)` 取静态资源；
2. 非 HTML 或 HEAD 请求直接返回；
3. 对包含 `__DOWNLOAD_BASE__` 的 HTML，按 `request.cf.country` 选择基地址：`CN` 用 Gitee，其余（含未知）用 GitHub，并设置 `cache-control: public, max-age=0, must-revalidate`。

### 修改内容

- 页面文案、区块、下载卡片：编辑 `download-site/index.html`、`css/site.css`、`js/site.js`。
- 调整下载地址或版本号：修改 `download-site/_worker.js` 顶部的 `DOWNLOAD_BASE_GITEE` / `DOWNLOAD_BASE_GITHUB`；下载页内所有安装包链接都写成 `__DOWNLOAD_BASE__/文件名`。
- 修改后在本地检查 JS 语法：

```bash
node --check download-site/js/site.js
node --check download-site/_worker.js
```

可用任意静态服务器（如 `python -m http.server`）查看页面外观；地区替换逻辑只有在 Pages 或本地 Pages 模拟环境才会执行。

### 部署到 Cloudflare Pages

首次创建项目（只需一次）：

```bash
cd workers
npx wrangler pages project create net-clipboard-site --production-branch=main
```

每次更新：

```bash
cd workers
npx wrangler pages deploy ../download-site --project-name=net-clipboard-site --branch=main --commit-dirty=true
```

验证：

```bash
curl -s -o /dev/null -w "%{http_code}\n" https://net-clipboard-site.pages.dev/
curl -s https://net-clipboard-site.pages.dev/ | grep -oE "https://(gitee|github)\.com/[^\"]+releases/download/v[0-9.]+" | sort -u
```

- 返回 200 且 HTML 中的 `__DOWNLOAD_BASE__` 已全部被替换为真实地址（从中国大陆访问一般解析到 Gitee）。
- 静态资源路径 `/css/site.css`、`/js/site.js`、`/assets/favicon.svg`、`/robots.txt` 应均返回 200。

### 自定义域名（可选）

目前站点使用 `https://net-clipboard-site.pages.dev`。如需绑定如 `download.zetai.site`，可在 Cloudflare 控制台 Pages 项目 → Custom domains 中添加；`_worker.js` 的地区分流不依赖域名，无需改动。

### 发布检查清单

- [ ] `node --check download-site/js/site.js`、`node --check download-site/_worker.js` 通过
- [ ] `index.html` 中不再残留未替换的占位符（`__DOWNLOAD_BASE__` 只应出现在 `_worker.js` 处理逻辑的预期位置）
- [ ] 新版本安装包已上传到 Gitee/GitHub Release，文件名与页面链接一致
- [ ] 部署后验证首页 200 与下载链接可用
