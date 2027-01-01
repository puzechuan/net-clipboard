import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    // 在主模块生成并挂载 StaticUTSAutoRegister，否则内置 UTS 模块（uni-storage 等）运行时报「模块不存在」
    id("io.dcloud.uts.auto-register")
}

// 正式签名配置：keystore.properties 不入版本库（见 .gitignore）
val keystoreProperties = Properties().apply {
    val file = rootProject.file("keystore.properties")
    if (file.exists()) file.inputStream().use { load(it) }
}

android {
    namespace = "com.zetai.clipboard"
    compileSdk {
        version = release(37)
    }

    defaultConfig {
        applicationId = "com.zetai.clipboard"
        minSdk = 24
        targetSdk = 37
        versionCode = 1
        versionName = "1.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }

    // 按 CPU 架构分渠道出包：arm64（主流真机）、arm32（兼容 32 位，含 arm64-v8a + armeabi-v7a）、x86（模拟器）
    flavorDimensions += "abi"
    productFlavors {
        create("arm64") {
            dimension = "abi"
            ndk {
                abiFilters += listOf("arm64-v8a")
            }
        }
        create("arm32") {
            dimension = "abi"
            ndk {
                abiFilters += listOf("arm64-v8a", "armeabi-v7a")
            }
        }
        create("x86") {
            dimension = "abi"
            ndk {
                abiFilters += listOf("x86", "x86_64")
            }
        }
    }

    signingConfigs {
        create("release") {
            val storePath = keystoreProperties.getProperty("STORE_FILE", "keystore/zetai-release.keystore")
            storeFile = rootProject.file(storePath)
            storePassword = keystoreProperties.getProperty("STORE_PASSWORD", "")
            keyAlias = keystoreProperties.getProperty("KEY_ALIAS", "")
            keyPassword = keystoreProperties.getProperty("KEY_PASSWORD", "")
        }
    }

    buildTypes {
        release {
            signingConfig = signingConfigs.getByName("release")
            // 关闭 R8 压缩/混淆：uni-app x 蒸汽模式通过 native 反射动态查找 Kotlin 类
            // （如 io.dcloud.uniappxv.shareddata.*），开启后页面渲染 peer 为空导致白屏
            optimization {
                enable = false
            }
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    androidResources {
        noCompress += listOf("uni-app-x-framework-vapor", "uni-app-x-framework-vapor-dev", "js")
        ignoreAssetsPattern = "!.svn:!.git:.*:!CVS:!thumbs.db:!picasa.ini:!*.scc:*~"
        additionalParameters += listOf("--auto-add-overlay")
    }

    packaging {
        resources {
            pickFirsts += listOf(
                "lib/*/libstlport_shared.so",
                "lib/*/libc++_shared.so",
            )
        }
        jniLibs {
            // 压缩 so 存储（安装时解压到应用目录），进一步减小 APK 体积
            useLegacyPackaging = true
        }
    }
}

dependencies {
    implementation(project(":clipboard"))
    implementation(project(":uts-clipboard-capture"))
    implementation(fileTree(mapOf("dir" to "../clipboard/libs", "include" to listOf("*.aar"))))
    implementation(libs.androidx.appcompat)
    implementation(libs.androidx.core.ktx)
    implementation(libs.material)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.espresso.core)
    androidTestImplementation(libs.androidx.junit)
}
