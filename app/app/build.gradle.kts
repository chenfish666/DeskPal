plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// 簽章金鑰不放在 repo。要讓新版能直接蓋過舊版安裝，用環境變數指定自己的金鑰（別名 deskpal）；
// 沒指定就用這台電腦自動產生的 debug 金鑰。
val keystorePath: String? = System.getenv("DESKPAL_KEYSTORE")

android {
    namespace = "tw.deskpal.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "tw.deskpal.app"
        minSdk = 26
        targetSdk = 35
        versionCode = 3
        versionName = "1.1.0"
    }

    if (!keystorePath.isNullOrEmpty()) {
        signingConfigs {
            getByName("debug") {
                storeFile = file(keystorePath)
                storePassword = System.getenv("DESKPAL_KEYSTORE_PASSWORD")
                keyAlias = "deskpal"
                keyPassword = System.getenv("DESKPAL_KEYSTORE_PASSWORD")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
    buildFeatures {
        compose = true
    }
    packaging {
        resources {
            excludes += setOf(
                "/META-INF/{AL2.0,LGPL2.1}",
                "META-INF/DEPENDENCIES",
                "META-INF/LICENSE*",
                "META-INF/NOTICE*",
                "META-INF/INDEX.LIST",
                "META-INF/versions/9/OSGI-INF/MANIFEST.MF",
            )
        }
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2025.04.00")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.10.1")

    // Claude API 官方 Java SDK（Kotlin 直接用）
    implementation("com.anthropic:anthropic-java:3.8.0")
}
