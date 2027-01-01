// Top-level build file where you can add configuration options common to all sub-projects/modules.
plugins {
    alias(libs.plugins.android.application) apply false
    alias(libs.plugins.android.library) apply false
}

buildscript {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
    dependencies {
        classpath("com.google.devtools.ksp:symbol-processing-gradle-plugin:2.3.16")
        classpath(files("./plugins/uts-kotlin-compiler-plugin-0.0.1.jar"))
        classpath(files("./plugins/uts-kotlin-gradle-plugin-0.0.1.jar"))
        classpath(files("./plugins/auto-register-gradle-plugin-1.0.0.jar")) // 仅蒸汽模式（Vapor）
        classpath(files("./plugins/auto-register-processor-1.0.0.jar")) // 仅蒸汽模式（Vapor）
    }
}
