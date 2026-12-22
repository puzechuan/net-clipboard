# uniappx/libs/

把原生 SDK（蒸汽模式 Vapor）的基础库 aar 全部拷到这里（约 25 个，以 SDK 实际为准）：

`app-common-release.aar`、`app-runtime-release.aar`、`breakpad-build-release.aar`、`uts-runtime-release.aar`、`ext-component-release.aar`、`uni-dialogPage-release.aar`、`uni-event-release.aar`、`uni-crash-release.aar`、`uni-getElementById-release.aar`、`uni-pullDownRefresh-release.aar`、`uni-storage-release.aar`、`uni-exit-release.aar`、`uni-theme-release.aar`、`uni-getAppBaseInfo-release.aar`、`uni-getDeviceInfo-release.aar`、`uni-getSystemInfo-release.aar`、`uni-getAccessibilityInfo-release.aar`、`uni-getAppAuthorizeSetting-release.aar`、`uni-getSystemSetting-release.aar`、`uni-openAppAuthorizeSetting-release.aar`、`uni-prompt-release.aar`、`uni-rpx2px-release.aar`、`uni-secure-network-release.aar`、`uni-uasm-release.aar`、`uni-convert2AbsFullPath-release.aar`

注意事项：

- `v8-inspector-release.aar`、`debug-server-release.aar` 仅调试用，**不要**放进正式包。
- HBuilderX 5.36-alpha 起若启用了 `v8-icu` 模块，需用 `app-runtime-withicu-release.aar` 替换 `app-runtime-release.aar`（本项目未启用）。
- 本项目 `manifest.json` 未启用 `v8-icu`，按上面列表拷贝即可。
