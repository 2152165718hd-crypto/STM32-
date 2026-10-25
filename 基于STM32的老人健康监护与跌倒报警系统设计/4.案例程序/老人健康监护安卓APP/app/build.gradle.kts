import java.util.Properties

fun escapeForBuildConfig(raw: String): String {
    return raw
        .replace("\\", "\\\\")
        .replace("\"", "\\\"")
}

fun loadProjectProperties(projectDir: File, primaryName: String): Properties {
    val props = Properties()
    val sourceFile = projectDir.resolve(primaryName)
    if (sourceFile.exists()) {
        sourceFile.inputStream().use(props::load)
    }
    return props
}

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

val oneNetProps = loadProjectProperties(rootProject.projectDir, "onenet.debug.properties")

fun oneNetProp(name: String, fallback: String): String {
    return oneNetProps.getProperty(name)?.trim().orEmpty().ifBlank { fallback }
}

android {
    namespace = "com.stm32.elderlycare"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.stm32.elderlycare"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "1.0.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        vectorDrawables {
            useSupportLibrary = true
        }

        buildConfigField("String", "ONENET_BASE_URL", "\"${escapeForBuildConfig(oneNetProp("baseUrl", "https://iot-api.heclouds.com"))}\"")
        buildConfigField("String", "ONENET_PRODUCT_ID", "\"${escapeForBuildConfig(oneNetProp("productId", "n3v6c9v918"))}\"")
        buildConfigField("String", "ONENET_DEVICE_NAME", "\"${escapeForBuildConfig(oneNetProp("deviceName", "don1ng"))}\"")
        buildConfigField("String", "ONENET_AUTHORIZATION", "\"${escapeForBuildConfig(oneNetProp("authorization", "version=2018-10-31&res=products%2Fn3v6c9v918%2Fdevices%2Fdon1ng&et=1861891200&method=md5&sign=Yhd4OZZ%2FU3JelgBU%2FHR5xA%3D%3D"))}\"")
        buildConfigField("long", "ONENET_POLL_INTERVAL_MS", "${oneNetProp("pollIntervalMs", "1000")}L")
        buildConfigField("long", "ONENET_DEVICE_TIMEOUT_MS", "${oneNetProp("deviceOnlineTimeoutMs", "15000")}L")
        buildConfigField("boolean", "LATENCY_TRACE", oneNetProp("latencyTrace", "false"))
        buildConfigField("int", "DEFAULT_HR_MAX", oneNetProp("defaultHrMax", "120"))
        buildConfigField("int", "DEFAULT_SPO2_MIN", oneNetProp("defaultSpo2Min", "90"))
    }

    buildTypes {
        debug {
            applicationIdSuffix = ".debug"
            versionNameSuffix = "-debug"
        }
        release {
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }

    packaging {
        resources {
            excludes += "/META-INF/{AL2.0,LGPL2.1}"
        }
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2024.10.01")
    implementation(composeBom)
    androidTestImplementation(composeBom)

    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.navigation:navigation-compose:2.8.3")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-graphics")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("com.google.android.material:material:1.12.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.9.0")
    implementation("com.squareup.okhttp3:okhttp:4.12.0")

    debugImplementation("androidx.compose.ui:ui-tooling")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
