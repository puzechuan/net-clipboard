# ZETAI 剪切板 · Android 客户端工程

Android Studio（Gradle Kotlin DSL）工程，对应 uni-app x **蒸汽模式（Vapor）** 离线打包与原生 UTS 插件。

- 包名 / applicationId：`com.zetai.clipboard`
- 应用 appid：`__UNI__851DFD2`
- 版本：`versionCode 1` / `versionName 1.0`（见 `app/build.gradle.kts`）
- 架构渠道（productFlavors）：`arm64`（arm64-v8a）、`arm32`（arm64-v8a + armeabi-v7a）、`x86`（x86 + x86_64）

## 目录结构

```
clipboard-app/
├── app/                          # APK 主模块
│   ├── build.gradle.kts          # applicationId、签名、版本、ABI 渠道、图标
│   └── src/main/                 # AndroidManifest（UniApplication）、图标、主题、混淆规则
├── clipboard/                    # uni-app x 容器库模块
│   ├── build.gradle.kts          # UTS / Vapor 插件、依赖
│   ├── libs/                     # 原生 SDK 基础库 aar（30 个，不入库，见下）
│   └── src/main/
│       ├── AndroidManifest.xml   # 入口 Activity（UniAppActivity）
│       └── assets/apps/__UNI__851DFD2/www/  # 前端导出资源（uni-app x 编译产物）
├── uts-clipboard-capture/        # 原生 UTS 插件模块
│   └── src/main/                 # 无障碍/后台采集与上传、快捷方式、小组件、磁贴、保活等（Kotlin）
├── plugins/                      # uni-app x UTS / Vapor Gradle 插件与注解处理器 jar
├── gradle/                       # wrapper 与 libs.versions.toml 版本目录
├── keystore/  keystore.properties  # 正式签名证书与密码（不入库）
└── gradlew  gradlew.bat  settings.gradle.kts  build.gradle.kts  gradle.properties
```

## 构建

前置条件：

- JDK 25（`gradle/gradle-daemon-jvm.properties` 指定 toolchain 25）；Android Studio 自带 JBR 25 可直接使用
- Android SDK（`local.properties` 中的 `sdk.dir`，不入库）
- `clipboard/libs/*.aar` 已放置（见下节）

```bash
./gradlew :app:assembleArm64Debug     # 调试包（arm64）
./gradlew :app:assembleArm64Release   # 正式包（arm64，使用 keystore 签名）
./gradlew :app:assembleArm32Release   # 兼容 32 位
./gradlew :app:assembleX86Release     # 模拟器
```

APK 输出在 `app/build/outputs/apk/<渠道>/<类型>/`。

说明：release 关闭了 R8 压缩/混淆（uni-app x 蒸汽模式通过反射动态查找 `io.dcloud.uniappxv.shareddata.*` 等类，开启会白屏）；`useLegacyPackaging = true` 压缩 so 存储以减小包体。

## 不入库的依赖

### 原生 SDK 基础库 aar

`clipboard/libs/` 下的 30 个 aar 约 126MB（`app-runtime-release.aar` 单文件约 120MB），已由 `.gitignore` 排除。从与前端导出版本一致的 uni-app x Android 原生 SDK（蒸汽模式）中拷贝到 `clipboard/libs/`，包含：

- 容器与运行时：`app-runtime-release.aar`、`app-common-release.aar`、`ext-component-release.aar`、`breakpad-build-release.aar`、`uts-runtime-release.aar`、`uni-uasm-release.aar`
- 内置模块：`uni-network`、`uni-clipboard`、`uni-form`、`uni-modal`、`uni-getNetworkType`、`uni-storage`、`uni-prompt`、`uni-theme`、`uni-secure-network`、`uni-rpx2px`、`uni-pullDownRefresh`、`uni-crash`、`uni-convert2AbsFullPath`、`uni-dialogPage`、`uni-event`、`uni-exit`、`uni-getAccessibilityInfo`、`uni-getAppAuthorizeSetting`、`uni-getAppBaseInfo`、`uni-getDeviceInfo`、`uni-getElementById`、`uni-getSystemInfo`、`uni-getSystemSetting`、`uni-openAppAuthorizeSetting`

旧版离线打包工程 `../android/` 的 `app/libs/README.md`、`uniappx/libs/README.md` 中有各模块用途与注意点（漏 `uni-form` 输入框不渲染、漏 `uni-modal` 弹窗无反应）。

### 签名

`keystore.properties`（`STORE_FILE` / `STORE_PASSWORD` / `KEY_ALIAS` / `KEY_PASSWORD`）与 `keystore/` 目录不入库，缺失时 release 签名会失败。

## 前端资源

`clipboard/src/main/assets/apps/__UNI__851DFD2/www/` 为 uni-app x 前端导出产物（`app-config.js`、`app-service.js`、`bytes/`、`static/` 等）。前端改动后需重新导出并覆盖该目录，再打包 APK。

## 相关工程

- `../android/`：早期 uni-app x 离线打包骨架（Gradle Groovy，保留作参考）
