# app/libs/

内置模块的本地依赖库放这里（按 HBuilderX 导出资源里的 `manifest.json` 中 `app-android.distribute.modules` 配置）。

当前项目导出清单包含：

| 模块 | 本地 aar | 线上依赖 | 说明 |
|---|---|---|---|
| `uni-network` | `uni-network-release.aar` | `com.squareup.okhttp3:okhttp:3.12.12`（已在 build.gradle） | `uni.request` |
| `uni-clipboard` | `uni-clipboard-release.aar` | 无 | `uni.getClipboardData` / `setClipboardData` |
| `uni-form` | `uni-form-release.aar` | 无 | `<input>` / `<textarea>` 原生实现；**漏了输入框不渲染** |
| `uni-modal` | `uni-modal-release.aar` | 无 | `uni.showModal`；**漏了所有确认弹窗无反应**（页面 `try/catch` 会吞掉异常） |
| `uni-getNetworkType` | `uni-getNetworkType-release.aar` | 无 | `uni.getNetworkType` |

`uni-storage`、`uni-prompt`（`uni.showToast`）、`uni-exit`、`uni-getDeviceInfo` 在蒸汽模式下已内置在基础库，无需额外配置。以上 5 个 aar 都在完整 SDK 的 `SDK/libs/` 下，**不在 25 个基础库清单里**，拷入后应为 30 个。

如果后续在 `manifest.json` 新增了其他模块（如 `uni-web-view`、`uni-camera`），按官方「内置模块配置」文档补齐 aar、线上依赖和插件注册。
