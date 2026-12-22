# plugins/

把下载的 uni-app x Android 原生 SDK（**蒸汽模式 Vapor** 版）`plugins/` 目录下的 gradle 插件 jar 拷到这里：

- `uts-kotlin-compiler-plugin-*.jar`
- `uts-kotlin-gradle-plugin-*.jar`
- `auto-register-gradle-plugin-*.jar`

`build.gradle` 用 `fileTree(dir: './plugins', include: ['*.jar'])` 加载，文件名带版本号也可以。

注意：HBuilderX 4.81-alpha 起升级过 gradle 插件，**SDK 版本与 HBuilderX 必须完全一致**，换了 SDK 记得同步替换这里的 jar。
