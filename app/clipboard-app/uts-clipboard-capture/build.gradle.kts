plugins {
    alias(libs.plugins.android.library)
    // 蒸汽模式（Vapor）的 UTS 插件需要同时应用这两个插件
    id("io.dcloud.uts.kotlin")
    id("io.dcloud.uts.auto-register")
}

android {
    // 必须与 UTS 插件编译产物的包名一致（与 app 的 JS 调用桥接名 uts-clipboard-capture 对应）
    namespace = "uts.sdk.modules.utsClipboardCapture"
    compileSdk {
        version = release(37)
    }

    defaultConfig {
        minSdk = 24
        // HBuilderX 5.36+ 崩溃模块 hook
        buildConfigField("String[]", "UTSHooksClassArray", "{\"uts.sdk.modules.DCloudUniCrash.CrashHook\"}")
    }

    buildFeatures {
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    androidResources {
        noCompress += listOf("uni-app-x-framework-vapor", "uni-app-x-framework-vapor-dev", "js")
    }

    packaging {
        resources {
            pickFirsts += listOf(
                "lib/*/libstlport_shared.so",
                "lib/*/libc++_shared.so",
            )
        }
        jniLibs {
            useLegacyPackaging = false
        }
    }
}

dependencies {
    // 编译期依赖原生 SDK 基础库（不重复打进插件模块，由 app 统一提供）
    compileOnly(fileTree(mapOf("dir" to "../clipboard/libs", "include" to listOf("*.aar"))))
    compileOnly("com.alibaba:fastjson:1.2.83")
    compileOnly("androidx.core:core-ktx:1.10.1")
    compileOnly("androidx.appcompat:appcompat:1.6.1")
    compileOnly("org.jetbrains.kotlinx:kotlinx-coroutines-core:1.7.3")
    compileOnly("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.7.3")
}
