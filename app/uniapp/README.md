# ZETAI 剪切板 · uni-app x 项目源码

本目录是从 git 历史（提交 `b7b524e`）恢复的 uni-app x 客户端源码，对应 Android 离线打包工程 `../clipboard-app/` 的前端与 UTS 插件源码。

- 应用名称：ZETAI剪切板
- appid：`__UNI__851DFD2`
- 版本：`1.0.1`（`manifest.json`）
- 形态：uni-app x 蒸汽模式（Vapor），`manifest.json` 中 `uni-app-x.vapor = true`

## 目录结构

```
uniapp/
├── App.uvue                # 应用入口与全局样式
├── main.js
├── manifest.json           # 应用配置（appid、版本、权限、Vapor 配置等）
├── pages.json              # 页面路由与 tabBar 配置
├── index.html
├── uni.scss
├── common/                 # 公共逻辑：api.js、capture.js
├── pages/                  # 页面：index / login / register / reset / history / devices / profile / settings / server / sync-settings
├── static/                 # 图标与 tabBar 图片
└── uni_modules/
    └── uts-clipboard-capture/   # 原生 UTS 插件（Android：无障碍采集、后台上传、保活、桌面快捷方式/小组件/磁贴、心跳等）
```

## 开发与导出

1. 使用 HBuilderX 打开本目录（uni-app x 项目）。
2. 修改页面或 UTS 插件后，按蒸汽模式离线打包流程导出前端资源：
   `pages/`、`manifest.json` 等编译产物输出为 `app-service.js`、`app-config.js`、`bytes/`、`static/` 等文件。
3. 将导出的前端资源覆盖到 Android 工程：
   `../clipboard-app/clipboard/src/main/assets/apps/__UNI__851DFD2/www/`
4. 在 `../clipboard-app/` 中重新构建 APK（见 `docs/build-android.md`）。

> `unpackage/`、`.hbuilderx/` 等 HBuilderX 本地生成目录已在 `.gitignore` 中忽略，不随仓库提交。
