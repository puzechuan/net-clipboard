# Android 客户端编译文档

Android 客户端为 Android Studio Gradle（Kotlin DSL）工程，对应 uni-app x **蒸汽模式（Vapor）** 离线打包，源码位于 `app/clipboard-app/`；uni-app x 前端与 UTS 插件源码位于 `app/uniapp/`（从 git 历史恢复的原始工程，修改页面/插件后需重新导出前端资源覆盖到 Android 工程的 assets 目录，见第 4.4 节）。

- 包名 / applicationId：`com.zetai.clipboard`
- 应用 appid：`__UNI__851DFD2`
- 版本：`versionCode 1` / `versionName 1.0`（`app/build.gradle.kts`）
- SDK：`compileSdk` / `targetSdk` 37，`minSdk` 24
- 架构渠道（productFlavors）：`arm64`（arm64-v8a）、`arm32`（arm64-v8a + armeabi-v7a）、`x86`（x86 + x86_64）

## 1. 环境要求

| 项目 | 要求 |
|------|------|
| JDK | 25（`gradle/gradle-daemon-jvm.properties` 指定 toolchain 25；Android Studio 自带 JBR 25 可直接使用） |
| Android Studio | 支持 AGP 9.5.3 的版本（或命令行 Gradle wrapper） |
| Android SDK | 安装 Platform 37 与对应 Build-Tools；`local.properties` 中配置 `sdk.dir`（不入库） |
| 网络 | 首次同步需访问 google() / mavenCentral() / jitpack / gradle 插件仓库（或配置镜像/代理） |

## 2. 目录结构

```
app/clipboard-app/
├── app/                          # APK 主模块
│   ├── build.gradle.kts          # applicationId、签名、版本、ABI 渠道、图标
│   └── src/main/                 # AndroidManifest（UniApplication）、图标、主题、混淆规则
├── clipboard/                    # uni-app x 容器库模块
│   ├── build.gradle.kts          # UTS / Vapor 插件、依赖
│   ├── libs/                     # 原生 SDK 基础库 aar（30 个，不入库，见第 4 节）
│   └── src/main/
│       ├── AndroidManifest.xml   # 入口 Activity（UniAppActivity）
│       └── assets/apps/__UNI__851DFD2/www/  # 前端导出资源（uni-app x 编译产物）
├── uts-clipboard-capture/        # 原生 UTS 插件模块（无障碍/后台采集与上传、快捷方式、小组件、磁贴、保活等，Kotlin）
├── plugins/                      # uni-app x UTS / Vapor Gradle 插件与注解处理器 jar
├── gradle/                       # wrapper 与 libs.versions.toml 版本目录
├── keystore/  keystore.properties  # 正式签名证书与密码（不入库）
└── gradlew  gradlew.bat  settings.gradle.kts  build.gradle.kts  gradle.properties
```

## 3. 编译

在 `app/clipboard-app/` 目录执行：

```bash
./gradlew :app:assembleArm64Debug     # 调试包（arm64）
./gradlew :app:assembleArm64Release   # 正式包（arm64，使用 keystore 签名）
./gradlew :app:assembleArm32Release   # 兼容 32 位设备（含 arm64-v8a + armeabi-v7a）
./gradlew :app:assembleX86Release     # x86 模拟器
```

Windows 命令行使用 `gradlew.bat`。也可以直接用 Android Studio 打开 `app/clipboard-app/`，选择对应 Build Variant 后构建。

APK 输出路径：`app/build/outputs/apk/<渠道>/<debug|release>/`。

构建说明：

- release 关闭 R8 压缩/混淆（`optimization.enable = false`）：uni-app x 蒸汽模式通过反射动态查找 `io.dcloud.uniappxv.shareddata.*` 等类，开启会导致页面白屏。
- `useLegacyPackaging = true`：压缩 so 存储以减小包体。
- 主模块应用了 `io.dcloud.uts.auto-register` 插件，用于生成并挂载 `StaticUTSAutoRegister`，否则内置 UTS 模块（如 uni-storage）运行时会报「模块不存在」。
- `settings.gradle.kts` 使用 `FAIL_ON_PROJECT_REPOS`，仓库统一在 `dependencyResolutionManagement` 中声明，新增依赖不要写到模块级 repositories。

## 4. 不入库的依赖准备

### 4.1 原生 SDK 基础库 aar

`clipboard/libs/` 下的 30 个 aar 共约 126MB（其中 `app-runtime-release.aar` 单文件约 120MB，超过 GitHub 单文件 100MB 限制），已被 `.gitignore` 排除，需要从与前端导出版本一致的 uni-app x Android 原生 SDK（蒸汽模式）中拷贝到 `clipboard/libs/`：

- 容器与运行时：`app-runtime-release.aar`、`app-common-release.aar`、`ext-component-release.aar`、`breakpad-build-release.aar`、`uts-runtime-release.aar`、`uni-uasm-release.aar`
- 内置模块：`uni-network`、`uni-clipboard`、`uni-form`、`uni-modal`、`uni-getNetworkType`、`uni-storage`、`uni-prompt`、`uni-theme`、`uni-secure-network`、`uni-rpx2px`、`uni-pullDownRefresh`、`uni-crash`、`uni-convert2AbsFullPath`、`uni-dialogPage`、`uni-event`、`uni-exit`、`uni-getAccessibilityInfo`、`uni-getAppAuthorizeSetting`、`uni-getAppBaseInfo`、`uni-getDeviceInfo`、`uni-getElementById`、`uni-getSystemInfo`、`uni-getSystemSetting`、`uni-openAppAuthorizeSetting`

注意：漏 `uni-form` 会导致 `<input>` / `<textarea>` 输入框不渲染；漏 `uni-modal` 会导致 `uni.showModal` 报「uni-modal 模块不存在」，所有确认弹窗点击无反应。

### 4.2 签名文件

`keystore.properties` 需要包含：

```properties
STORE_FILE=keystore/zetai-release.keystore
STORE_PASSWORD=你的证书密码
KEY_ALIAS=你的别名
KEY_PASSWORD=你的密钥密码
```

- `STORE_FILE` 为相对工程根目录的路径（默认 `keystore/zetai-release.keystore`）。
- `keystore/` 目录与 `keystore.properties` 均不入库，缺失时 release 构建的签名会失败（debug 包使用默认 debug 签名，不受影响）。

### 4.3 本地 SDK 路径

`local.properties`（不入库）示例：

```properties
sdk.dir=C\:\\Users\\<用户名>\\AppData\\Local\\Android\\Sdk
```

Android Studio 打开工程时会自动生成或提示配置。

### 4.4 前端资源

`clipboard/src/main/assets/apps/__UNI__851DFD2/www/` 为 uni-app x 前端导出产物（`app-config.js`、`app-service.js`、`bytes/`、`static/` 等），已随仓库提交。前端改动后需要重新导出并覆盖该目录，再重新打包 APK。

## 5. 客户端配置与联调

- 服务端地址默认为 `https://clipboard.zetai.site`（可在应用设置中修改为自建 Worker 地址）。
- 登录使用账号密码，请求头携带 `X-Client: app`，服务端返回 Bearer token；剪贴板推送带 `source: app`。
- 如连接自建服务端，需确保 Worker 已部署并允许该客户端类型（见 `docs/deploy-workers.md`）。

## 6. 发布

1. 确认版本号已更新：`app/build.gradle.kts` 中的 `versionCode` 与 `versionName`。
2. 构建正式包：`./gradlew :app:assembleArm64Release`（按需同时构建 arm32 等渠道）。
3. 将 APK 重命名为 Release 附件名并上传到 GitHub / Gitee 的对应 Release（下载页目前引用 `clipboard_arm64.apk` 等文件名，上传时保持一致或在下载页同步修改）。
4. 如果下载站或网页下载页引用了新的文件名/版本，按 `docs/build-web.md` 更新对应链接与常量。

## 7. 常见问题

| 现象 | 原因 / 处理 |
|------|-------------|
| Gradle 提示找不到 Java 25 | 未设置 JAVA_HOME 或 Android Studio JBR 版本不符；使用 Android Studio 内置 JBR 25 或安装 JDK 25 |
| 依赖解析失败 | 网络无法访问 Google/Maven 仓库；配置代理或镜像；注意仓库声明集中在 `settings.gradle.kts` |
| 编译报找不到 aar 或类缺失 | `clipboard/libs/` 未放置完整 30 个 aar，或版本与前端导出不一致 |
| 页面白屏 | 不要开启 R8 压缩/混淆；确认 `optimization.enable = false` 保持关闭 |
| 输入框不渲染 / 弹窗无反应 | 缺少 `uni-form` / `uni-modal` 等内置模块 aar |
| release 签名失败 | `keystore.properties` 与 `keystore/*.keystore` 缺失或密码/别名错误 |
| 构建后界面仍是旧版 | 修改的 uni-app x 前端未重新导出并覆盖 `clipboard/src/main/assets/apps/__UNI__851DFD2/www/` |
