plugins {
  id("com.android.application")
  id("org.jetbrains.kotlin.android")
}

android {
  namespace = "com.nexus.sovereign"
  compileSdk = 34
  buildToolsVersion = "34.0.0"
  ndkVersion = "26.3.11579264"

  defaultConfig {
    applicationId = "com.nexus.sovereign"
    minSdk = 26
    targetSdk = 34
    versionCode = 300
    versionName = "3.0.0"

    val serverUrl = (project.findProperty("NEXUS_SERVER_URL") as String?) ?: "https://192.168.1.100:3443"
    val certPin = (project.findProperty("NEXUS_CERT_PIN_SHA256") as String?) ?: ""
    buildConfigField("String", "NEXUS_SERVER_URL", "\"$serverUrl\"")
    buildConfigField("String", "NEXUS_CERT_PIN_SHA256", "\"$certPin\"")

    ndk {
      abiFilters("arm64-v8a", "armeabi-v7a", "x86_64")
    }
    externalNativeBuild {
      cmake {
        cppFlags += listOf("-std=c++20")
      }
    }
  }

  signingConfigs {
    create("release") {
      val ksPass = System.getenv("NEXUS_KEYSTORE_PASS") ?: "nexusSovereign2026"
      storeFile = file("nexus-release.jks")
      storePassword = ksPass
      keyAlias = "nexus"
      keyPassword = ksPass
      enableV1Signing = true
      enableV2Signing = true
    }
  }

  buildTypes {
    getByName("release") {
      isMinifyEnabled = false
      signingConfig = signingConfigs.getByName("release")
    }
  }

  buildFeatures {
    buildConfig = true
  }

  externalNativeBuild {
    cmake {
      path = file("src/main/cpp/CMakeLists.txt")
      version = "3.22.1"
    }
  }

  compileOptions {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
  }
  kotlinOptions {
    jvmTarget = "17"
  }
}
