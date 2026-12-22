# app/libs/

内置模块的本地依赖库放这里（按 HBuilderX 导出资源里的 `manifest.json` 中 `app-android.distribute.modules` 配置）。

当前项目导出清单包含：

| 模块 | 本地 aar | 线上依赖 |
|---|---|---|
| `uni-network` | `uni-network-release.aar` | `com.squareup.okhttp3:okhttp:3.12.12`（已在 build.gradle） |
| `uni-clipboard` | `uni-clipboard-release.aar` | 无 |
| `uni-form` | `uni-form-release.aar` | 无 |

`uni-storage`、`uni-prompt`、`uni-exit`、`uni-getDeviceInfo` 在蒸汽模式下已内置在基础库，无需额外配置。

如果后续在 `manifest.json` 新增了其他模块（如 `uni-web-view`、`uni-camera`），按官方「内置模块配置」文档补齐 aar、线上依赖和插件注册。
