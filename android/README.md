# ZETAI 剪切板 · Android 本地（离线）打包工程

uni-app x **蒸汽模式（Vapor）** 的 Android Studio 离线打包骨架，对应 `app/clipboard-app`。

- 应用 appid：`__UNI__851DFD2`
- 版本：`versionCode 100` / `versionName 1.0.1`（与 `app/clipboard-app/manifest.json` 一致）
- 支持架构：`arm64-v8a`、`armeabi-v7a`
- 包名占位：`site.zetai.clipboard`（**需与 DCloud 后台登记并绑定离线 AppKey 的包名一致**，不一致时改 `app/build.gradle` 的 `applicationId` 与 `namespace`）

## 版本基线

| 组件 | 版本 |
|---|---|
| HBuilderX / uni-app x 原生 SDK | 必须完全一致，当前正式版 `5.39.2026120809`（蒸汽模式 SDK） |
| Android Studio | Quail 3 \| 2026.1.3 或更新 |
| Gradle | 9.2.1 |
| Android Gradle 插件 | 9.0.1 |
| Kotlin | 2.2.0（`gradle.properties` 已关闭 AGP 9 内置 Kotlin 以配套 UTS 插件） |
| KSP | 2.3.11 |
| JDK | 17 |
| minSdk / compileSdk | 23 / 36 |

## 目录结构

```
android/
├── app/                              # 应用主模块（可执行 APK）
│   ├── build.gradle                  # applicationId、版本号、依赖、Vapor 打包配置
│   ├── src/main/AndroidManifest.xml  # UniApplication / DCLOUD_UNI_APPID / DCLOUD_CHANNEL / dcloud_appkey
│   ├── src/main/assets/apps/         # ← HBuilderX 导出的应用资源放这里（__UNI__851DFD2/）
│   ├── src/main/res/                 # 应用图标、app_name
│   └── libs/                         # 内置模块 aar（uni-network / uni-clipboard / uni-form）
├── uniappx/                          # uni-app x 原生 SDK 包装模块
│   ├── build.gradle                  # UTS gradle 插件 + SDK 依赖 + Vapor 配置
│   ├── src/main/AndroidManifest.xml  # 入口 Activity（io.dcloud.uniappxv.UniAppActivity）+ 启动项
│   └── libs/                         # 原生 SDK 基础库 aar（25 个）
├── uts-clipboard-capture/            # 本项目 UTS 插件对应的 Android Library 模块
│   ├── build.gradle
│   └── src/main/
│       ├── AndroidManifest.xml       # 桌面图标快捷方式 + 桌面小组件 + 选中文本菜单 + 系统分享 + 控制中心磁贴 + 无障碍服务
│       ├── res/                      # 插件字符串、快捷方式/小组件图标与布局、无障碍配置
│       └── java/uts/sdk/modules/utsClipboardCapture/
│           ├── BackgroundUploader.kt
│           ├── CaptureStore.kt
│           ├── ClipboardCaptureService.kt
│           ├── KeepAliveManager.kt
│           ├── KeepAlivePermissionActivity.kt
│           ├── KeepAliveService.kt
│           ├── ProcessTextActivity.kt
│           ├── RemoteClipboardSyncer.kt
│           ├── RemoteCopyActivity.kt
│           ├── SessionHeartbeat.kt
│           ├── ShareSyncActivity.kt
│           ├── SyncNowActivity.kt
│           ├── SyncTileManager.kt
│           ├── SyncTileService.kt
│           └── index.kt              # UTS 编译生成的桥接/注册代码（每次改 index.uts 后需更新）
├── plugins/                          # 原生 SDK 的 gradle 插件 jar
├── build.gradle / settings.gradle / gradle.properties
└── gradle/wrapper/gradle-wrapper.properties
```

## 一次性准备步骤

### 1. 下载原生 SDK

下载与 HBuilderX **完全一致**版本的 [uni-app x Android 原生 SDK（蒸汽模式）](https://doc.dcloud.net.cn/uni-app-x/native/download/android.html)，解压得到 `libs/`、`plugins/` 等目录。

### 2. 拷贝 gradle 插件与基础库 aar

- 把 SDK `plugins/` 下的 `uts-kotlin-compiler-plugin-*.jar`、`uts-kotlin-gradle-plugin-*.jar`、`auto-register-gradle-plugin-*.jar` 拷到 `android/plugins/`。
- 把 SDK 中 25 个蒸汽模式基础库 aar 拷到 `android/uniappx/libs/`（清单见 `uniappx/libs/README.md`；**不要**放 `debug-server-release.aar`、`v8-inspector-release.aar`）。
- 把内置模块 aar 拷到 `android/app/libs/`：`uni-network-release.aar`、`uni-clipboard-release.aar`、`uni-form-release.aar`、`uni-modal-release.aar`、`uni-getNetworkType-release.aar`（清单与说明见 `app/libs/README.md`）。这些 aar 在完整 SDK 的 `SDK/libs/` 下，不在 25 个基础库清单里：**漏了 `uni-form` 会导致 `<input>` / `<textarea>` 输入框不渲染；漏了 `uni-modal` 会导致 `uni.showModal` 报「uni-modal 模块不存在」，所有确认弹窗点击无反应**。

### 3. 导出本地打包 App 资源并拷入工程

HBuilderX 中：**发行 → 原生App-本地打包 → 生成本地打包App资源**（注意：先保证 `index.uts` 已修复并随工程生效）。

1. 把导出目录下与 appid 对应的目录（`app-android/__UNI__851DFD2/`）整体拷到 `android/app/src/main/assets/apps/__UNI__851DFD2/`。
   - `assets/apps` 下的目录名必须与 `AndroidManifest.xml` 的 `DCLOUD_UNI_APPID` 一致。
2. 把导出的 UTS 插件编译产物中生成的 `index.kt` 同步到
   `android/uts-clipboard-capture/src/main/java/uts/sdk/modules/utsClipboardCapture/index.kt`。
   导出路径通常为 `unpackage/resource/app-android/uni_modules/uts-clipboard-capture/utssdk/app-android/src/index.kt`（以实际导出目录为准）。
   当前仓库里已放了一份从 `unpackage/dist/build/...` 拷贝的版本，**每次修改 `index.uts` 后都要重新导出并覆盖**。
   - 如果导出的 `src/` 中除 `index.kt` 外还有其它 `.kt` 文件，`CaptureStore.kt` / `ClipboardCaptureService.kt` / `ProcessTextActivity.kt` / `ShareSyncActivity.kt` 等已在本模块中，无需重复覆盖（内容相同即可）。

### 4. 配置离线打包 AppKey

在 DCloud 开发者后台 →「应用 → 离线打包 Key 管理」申请离线打包 AppKey（绑定包名 + 签名证书 SHA1/MD5），替换 `app/src/main/AndroidManifest.xml` 中的：

```xml
<meta-data
    android:name="dcloud_appkey"
    android:value="REPLACE_WITH_DCLOUD_OFFLINE_APPKEY" />
```

### 5. 包名与签名

- 若 DCloud 后台登记的包名不是 `site.zetai.clipboard`，修改 `app/build.gradle` 的 `applicationId` 与 `namespace`。
- 在 Android Studio 中配置 release 签名（`Build → Generate Signed App Bundle / APK`），签名证书必须与 AppKey 绑定时使用的证书一致。

## 构建

用 Android Studio 打开 `android/` 目录，等待 Gradle 同步后：

- 调试运行：连接真机，直接 Run `app`。
- 命令行出包（首次在 AS 同步后会自动生成 `gradlew` / wrapper jar）：

```bash
cd android
./gradlew assembleRelease
```

APK 输出在 `app/build/outputs/apk/release/`。

> 提示：本骨架未提交 `gradlew` 与 `gradle-wrapper.jar`，由 Android Studio 打开时自动生成；`gradle-wrapper.properties` 已固定 Gradle 9.2.1。如果你的 Android Studio 较旧（不支持 AGP 9.0.1），请升级 Android Studio，或按官方旧版文档整体降级 AGP/Gradle/Kotlin。

## 桌面图标长按菜单（立即同步）

- `res/xml/zetai_shortcuts.xml` 定义了静态 App Shortcut（`zetai_sync_now`），通过插件清单合并到主 App 启动页 `io.dcloud.uniappxv.UniAppActivity` 的 `android.app.shortcuts` 元数据，安装后长按桌面 ZETAI 图标即可看到带 `@drawable/ic_zetai_shortcut_sync` 图标的「立即同步」项，无需先打开 App。
- 点击后以 `ACTION_SYNC_NOW` 直接打开主页面 `io.dcloud.uniappxv.UniAppActivity`，由 `SyncOnMainLauncher`（插件注册 `ActivityLifecycleCallbacks`，`index.uts` 加载时安装）在前台读取系统剪贴板第一条文本（`primaryClip.getItemAt(0)`），入队上传待发队列，再调用 `RemoteClipboardSyncer.syncNow()` 拉取其他设备最新记录写入本机剪贴板，完成后 Toast 并自动 `finish()` 关闭主页面回到桌面。未登录时 Toast 提示「请先登录账号」。
- 不再使用透明悬浮 Activity：ColorOS 上透明 Activity 置顶会重绘状态栏为黑色，并可能触发桌面图标重载/消失，改由主页面承接后彻底规避。

## 桌面小组件（点击立即同步）

- `SyncWidgetProvider`（`AppWidgetProvider`）由 `AndroidManifest.xml` 中的 `APPWIDGET_UPDATE` receiver（`exported="true"`，否则 ColorOS 卡片中心不会收录）注册，配置见 `res/xml/zetai_sync_widget_info.xml`（2×2，`updatePeriodMillis=1800000` 由系统定期重绑），外观见 `res/layout/zetai_sync_widget.xml` + `res/drawable/zetai_widget_bg.xml` + `res/drawable/ic_zetai_widget_sync.xml`（浅色半透明圆角卡片 + 蓝色同步箭头 +「立即同步 / 剪贴板同步」）。
- 点击坑：ColorOS 要求 AppWidget 的点击 Intent 带明确 `action`（这里设为 `com.zetai.clipboard.ACTION_SYNC_NOW` + `CATEGORY_DEFAULT` + 显式 component），否则桌面会忽略 `PendingIntent`；另外进程重启后桌面可能丢失点击绑定，因此 `KeepAliveManager.start()` 在 App 回到前台时调用 `SyncWidgetProvider.updateAll()` 重新 `updateAppWidget`。
- 添加路径：桌面长按空白处 → 卡片 → 全部卡片 → `#` 插件 →「立即同步」。ColorOS 卡片中心按应用名分组（Z 分组）只收录 OPPO 服务卡片，第三方标准 Android AppWidget 统一归在「# 插件」分组，因此不会出现在 ZETAI 应用名那一栏。
- 点击小组件与长按图标菜单走同一条链路：以 `ACTION_SYNC_NOW` 打开主页面，在前台同步剪贴板第一条内容并拉取其他设备最新记录，完成后 Toast 并自动关闭主页面。Android 10+ 限制只有前台应用/输入法可读取剪贴板，因此必须由主页面短暂置顶。

## 系统分享（分享文本 → 同步到 ZETAI 剪切板）

- 插件清单注册了 `ShareSyncActivity`（`ACTION_SEND` + `text/plain`，透明无标题主题），系统分享面板中显示为「同步到 ZETAI 剪切板」。
- 点击后取 `EXTRA_TEXT`（缺失时回退 `ClipData` 文本），去掉首尾空白后调用 `CaptureStore.enqueueExplicit()` 入队，再由 `BackgroundUploader.submitAndReport()` 在原生层直传 `/api/clipboard`，并按实际结果提示「已同步到 ZETAI」或「同步失败，打开 ZETAI 后将自动重试」。
- 这是用户显式操作，不受「后台监听」开关限制；但依赖已保存的同步配置（登录后的服务地址 / token / 设备名），未登录时会提示并打开 App。上传失败的文本保留在 `pending` 队列，回到 App 后由 `flushPendingUploads()` 兜底重试。

## 控制中心同步按钮（系统快捷设置磁贴）

- 新增 `SyncTileService`（`QS_TILE`，`BIND_QUICK_SETTINGS_TILE`，`android:enabled="false"`）与 `SyncTileManager`：**仅在登录后可用**——`CaptureStore.setSyncConfig()` 写入配置时按 token/server 是否为空动态启用/禁用组件；未登录时系统控制中心的「编辑/添加磁贴」列表里不会出现它，退出登录（token 清空）后组件被禁用并自动从控制中心移除。
- 「同步设置」页新增「控制中心同步」卡片：未登录显示「登录后可添加」并拦截点击；登录后点「添加到控制中心」调用 `SyncTileManager.requestAddTile()`（Android 13+ 通过 `StatusBarManager.requestAddTileService()` 弹系统确认框，结果 Toast 提示；Android 12 及以下返回 `false`，由页面提示在控制中心编辑中添加）。
- 点按磁贴：`SyncTileService.onClick()` 拉起透明的 `SyncNowActivity`（锁屏时先 `unlockAndRun`），在前台读取当前系统剪贴板（去回环后 `CaptureStore.enqueueManual`）、调用 `BackgroundUploader.flushSync()` 上传队列、`RemoteClipboardSyncer.syncNow()` 立即拉取其他设备最新记录并写入本机剪贴板（前台可写），完成后 Toast「已同步 / 同步失败」并自动关闭。
- UTS 新增导出 `requestAddSyncTile()`（`methodId=15`），对应 `interface.uts` / `index.uts` / `index.kt` 与 `common/api.js` 封装均已同步。

## 后台保活（常驻通知 + 电池优化白名单）

- 插件清单 `uts-clipboard-capture/src/main/AndroidManifest.xml` 已声明：
  - `FOREGROUND_SERVICE`、`FOREGROUND_SERVICE_SPECIAL_USE`（Android 14+ 前台服务类型 `specialUse`）
  - `POST_NOTIFICATIONS`（Android 13+ 展示常驻通知的运行时权限）
  - `REQUEST_IGNORE_BATTERY_OPTIMIZATIONS`（申请「忽略电池优化」）
- 原生入口：`KeepAliveService`（前台通知，点按回到应用）、`KeepAlivePermissionActivity`（透明页请求通知权限）、`KeepAliveManager`（开关服务、查询与跳转电池优化设置）。
- JS 侧在「同步设置 → 后台保活」提供两项：
  - **常驻前台通知**：登录且未手动关闭保活，并在「已开启无障碍后台监听且系统已授权」或「已开启跨设备自动写入」之一成立时，由 `syncNativeConfig()` 自动启动/停止；开启时请求通知权限。
  - **忽略电池优化**：优先弹系统「允许应用始终在后台运行」确认框，不支持时退回电池优化列表；页面每 500ms 轮询直到状态生效。
- 注意：前台通知只能提升进程存活率、减少被 OEM 清理；**不能**绕过 Android 10+ 的后台剪贴板限制。从最近任务划掉 App 或强行停止后，前台服务会停止，系统也会自动关闭无障碍服务。

## 登录状态心跳（每小时上报）

- 服务端 `POST /api/heartbeat` 刷新该设备会话的最近登录时间，并把有效期从当前时刻顺延 7 天；连续 7 天没有上报过的设备会话视为已注销（`401`，需重新登录）。
- 原生：`KeepAliveService` 的轮询回调顺带调用 `SessionHeartbeat.maybeReport()`，按 `session_heartbeat_at`（SharedPreferences）节流，每小时最多请求一次 `/api/heartbeat`；切换账号/退出登录（token 变化）时重置该时间。
- JS：`common/capture.js` 的 `ensureHeartbeat()` 在 `syncNativeConfig()`（登录、回到前台、设置变更）时按 `net_clipboard_heartbeat_at`（本地存储）节流上报，并启动每小时定时器；进程存活时与原生服务互为兜底。
- 设备列表与「设备管理」中的「最近登录」展示的就是心跳上报时间；控制台会话列表同样显示最近登录时间。

## 跨设备自动写入（其他设备 → 本机剪贴板）

- 开关：同步设置 →「跨设备同步 → 自动写入本机剪贴板」（默认开启，本地设置项 `remoteWrite`），开启时同步用 `setRemoteWrite` 下发到原生，切换账号/退出登录会重置游标。
- 原生：`KeepAliveService` 每 4 秒调用 `RemoteClipboardSyncer.poll()`，GET `/api/clipboard/history?limit=50`，对比本机设备名与游标 `remote_last_id`，只取「其他设备」的新记录中最新一条；首次开启/换账号只建立基线不写入；本机自己上传的记录只推进游标，避免回环。写剪贴板前调用 `CaptureStore.markLocalWrite`，打断无障碍采集回环。
- **系统限制（重要）**：Android 10+ 限制后台读剪贴板；部分 ROM（实测 realme RMX3800 / ColorOS Android 16）还把 `WRITE_CLIPBOARD` 的 AppOps 设为 `foreground`，后台 `setPrimaryClip` 会被静默拒绝（`clipboardAccessAllowed: op=30 result=false`，不抛异常），无障碍服务与前台服务均不豁免。
  - App 在前台：`RemoteClipboardSyncer.writeNow()` 直接写入并校验；
  - App 在后台：暂存 `remote_pending` 并发布通知「收到其他设备的剪贴板内容」（渠道 `zetai_remote_clip`，点按启动透明页 `RemoteCopyActivity` 在前台完成写入并立即结束）；若直接打开 ZETAI，`syncNativeConfig()` 调用 `flushRemoteWrite` 自动补写并清除通知。
  - 关闭开关或退出登录时清理暂存与通知。
- 新增插件文件：`RemoteClipboardSyncer.kt`、`RemoteCopyActivity.kt`（插件清单已注册透明 Activity），`strings.xml` 增加通知文案。

## 验证清单（真机）

1. 启动应用不弹出「SDK 与 HBuilderX 版本不一致」，直接进入 uni-app x 首页。
2. 登录后能看到设备与剪贴板记录，推送/同步正常（`uni-network` 生效）。
3. 系统设置 → 无障碍 中出现「ZETAI 剪贴板监听」，开启后后台复制文本可被采集。
4. 长按桌面 ZETAI 图标 → 菜单出现带同步图标的「立即同步」：点按后进入主页面，Toast「正在同步… / 同步完成」，系统剪贴板第一条内容上传，其他设备最新记录写入本机剪贴板，随后主页面自动关闭回到桌面（静态 App Shortcut 生效）。
5. 桌面长按空白处 → 卡片 → 全部卡片 → # 插件 → 添加「立即同步」小组件，点按小组件 → 同样进入主页面完成同步并自动关闭（AppWidget 生效）。
6. 任意 App 选中文字 → 系统菜单出现「同步到 ZETAI」，点击后回到 App 可上传（`PROCESS_TEXT` 生效）。
7. 任意 App 点分享 → 分享面板出现「同步到 ZETAI 剪切板」，点击后提示「已同步到 ZETAI」，其他设备的剪贴板历史出现该文本（`ACTION_SEND` 生效）；未登录时点击会提示并打开 App。
8. 同步设置 → 后台保活：「常驻前台通知」运行中时通知栏出现「ZETAI 剪切板同步中」；「忽略电池优化」显示「已允许后台运行」。
9. 控制中心同步按钮：未登录时系统控制中心编辑列表无「ZETAI 同步」；登录后在「同步设置」页点「添加到控制中心」出现系统确认框，确认后控制中心出现磁贴；点按磁贴依次上传当前剪贴板并拉取其他设备最新记录，Toast 提示「已同步」；退出登录后磁贴自动从控制中心移除。
10. 同步设置 → 跨设备同步：另一设备/curl 推送新记录，App 在前台时本机剪贴板自动更新；App 在后台时收到通知，点按通知或回到 App 后本机剪贴板更新（可用 App「同步」页的当前剪贴板内容或输入框粘贴验证）；关闭开关后不再写入。
11. 登录状态心跳：启动 App / 常驻服务运行时 logcat 可见 `ZetaiHeartbeat: heartbeat ok`，服务端设备列表的 `last_login_at` / `last_active_at` 更新为上报时刻，`expires_at` 顺延 7 天；`shared_prefs/zetai_capture.xml` 中 `session_heartbeat_at` 记录上报时间。

## 常见问题

- **启动仍是默认 Hello World / 白屏**：`assets/apps/__UNI__851DFD2` 没放对，或 `DCLOUD_UNI_APPID` 不一致；确认入口 Activity 为 `io.dcloud.uniappxv.UniAppActivity`。
- **启动提示版本不一致**：HBuilderX 导出资源的版本与下载的原生 SDK 版本不一致。
- **AppKey 校验失败**：`dcloud_appkey` 未替换，或包名/签名 SHA1 与 DCloud 后台绑定信息不一致。
- **找不到 uts-clipboard-capture 的方法**：`index.kt` 没更新，或 UTS 模块 `namespace` 与包名 `uts.sdk.modules.utsClipboardCapture` 不一致。
- **无障碍服务/选中文本菜单不出现**：插件清单未合并进 APK；检查 `uts-clipboard-capture` 模块的 `AndroidManifest.xml` 与 `res/xml/zetai_accessibility_config.xml` 是否存在。
- **Kotlin 编译报 `appContext` / `Unresolved reference`**：`index.uts` 必须使用已修复版本（直接内联 `UTSAndroid.getAppContext()`，不要抽无返回类型的辅助函数），重新导出后覆盖 `index.kt`。

参考文档：[Android 原生工程配置（蒸汽模式）](https://doc.dcloud.net.cn/uni-app-x/native/use/android.html)、[配置 UTS 插件](https://doc.dcloud.net.cn/uni-app-x/native/use/androiduts.html)、[内置模块配置](https://doc.dcloud.net.cn/uni-app-x/native/modules/android/others.html)。
