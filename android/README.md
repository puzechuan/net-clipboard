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
│       ├── AndroidManifest.xml       # 选中文本菜单 + 无障碍服务
│       ├── res/                      # 插件字符串与无障碍配置
│       └── java/uts/sdk/modules/utsClipboardCapture/
│           ├── CaptureStore.kt
│           ├── ClipboardCaptureService.kt
│           ├── ProcessTextActivity.kt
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
   - 如果导出的 `src/` 中除 `index.kt` 外还有其它 `.kt` 文件，`CaptureStore.kt` / `ClipboardCaptureService.kt` / `ProcessTextActivity.kt` 已在本模块中，无需重复覆盖（内容相同即可）。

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

## 验证清单（真机）

1. 启动应用不弹出「SDK 与 HBuilderX 版本不一致」，直接进入 uni-app x 首页。
2. 登录后能看到设备与剪贴板记录，推送/同步正常（`uni-network` 生效）。
3. 系统设置 → 无障碍 中出现「ZETAI 剪贴板监听」，开启后后台复制文本可被采集。
4. 任意 App 选中文字 → 系统菜单出现「同步到 ZETAI」，点击后回到 App 可上传（`PROCESS_TEXT` 生效）。

## 常见问题

- **启动仍是默认 Hello World / 白屏**：`assets/apps/__UNI__851DFD2` 没放对，或 `DCLOUD_UNI_APPID` 不一致；确认入口 Activity 为 `io.dcloud.uniappxv.UniAppActivity`。
- **启动提示版本不一致**：HBuilderX 导出资源的版本与下载的原生 SDK 版本不一致。
- **AppKey 校验失败**：`dcloud_appkey` 未替换，或包名/签名 SHA1 与 DCloud 后台绑定信息不一致。
- **找不到 uts-clipboard-capture 的方法**：`index.kt` 没更新，或 UTS 模块 `namespace` 与包名 `uts.sdk.modules.utsClipboardCapture` 不一致。
- **无障碍服务/选中文本菜单不出现**：插件清单未合并进 APK；检查 `uts-clipboard-capture` 模块的 `AndroidManifest.xml` 与 `res/xml/zetai_accessibility_config.xml` 是否存在。
- **Kotlin 编译报 `appContext` / `Unresolved reference`**：`index.uts` 必须使用已修复版本（直接内联 `UTSAndroid.getAppContext()`，不要抽无返回类型的辅助函数），重新导出后覆盖 `index.kt`。

参考文档：[Android 原生工程配置（蒸汽模式）](https://doc.dcloud.net.cn/uni-app-x/native/use/android.html)、[配置 UTS 插件](https://doc.dcloud.net.cn/uni-app-x/native/use/androiduts.html)、[内置模块配置](https://doc.dcloud.net.cn/uni-app-x/native/modules/android/others.html)。
