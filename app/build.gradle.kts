plugins {
    id("com.android.application")
}
android {
    namespace = "dev.darkland"
    compileSdk = 37
    defaultConfig {
        applicationId = "dev.darkland"
        minSdk = 23
        targetSdk = 35
        versionCode = 9
        versionName = "0.6.1"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        externalNativeBuild {
            cmake { arguments += listOf("-DDARKLAND_BUILD_CLI=OFF", "-DDARKLAND_BUILD_TESTS=OFF", "-DBUILD_TESTING=OFF")
                targets += listOf("darkland", "darklandsh")
            }
        }
    }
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
