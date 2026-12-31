plugins {
    id("com.android.application")
}
android {
    namespace = "dev.darkland"
    compileSdk = 37
    defaultConfig {
        applicationId = "dev.darkland"
        minSdk = 23
        // Stays at 28 on purpose: from 29 on, Android forbids executing files in the
        // app's data directory, which is where bootstrap and apt packages live.
        targetSdk = 28
        versionCode = 17
        versionName = "0.11.0"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        externalNativeBuild {
            cmake { arguments += listOf("-DDARKLAND_BUILD_CLI=OFF", "-DDARKLAND_BUILD_TESTS=OFF", "-DBUILD_TESTING=OFF")
                targets += listOf("darkland", "darklandsh")
            }
        }
    }
    buildFeatures { buildConfig = true }
    lint { disable += "ExpiredTargetSdkVersion" } // not published on Google Play
    packaging { jniLibs { useLegacyPackaging = true } }
    val keystore = System.getenv("KEYSTORE_FILE")
    signingConfigs {
        if (keystore != null) create("release") {
            storeFile = file(keystore)
            storePassword = System.getenv("KEYSTORE_PASSWORD")
            keyAlias = System.getenv("KEY_ALIAS")
            keyPassword = System.getenv("KEYSTORE_PASSWORD")
        }
    }
    buildTypes {
        debug { applicationIdSuffix = ".debug"; versionNameSuffix = "-debug" }
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.findByName("release")
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }
    externalNativeBuild {
        cmake { path = file("../CMakeLists.txt"); version = "3.22.1" }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}
