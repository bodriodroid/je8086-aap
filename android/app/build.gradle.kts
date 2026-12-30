plugins {
    id("com.android.application")
}

android {
    namespace = "org.bodriodroid.je8086"
    compileSdk = 37
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = "org.bodriodroid.je8086"
        minSdk = 29
        targetSdk = 37
        versionCode = 1
        versionName = "0.1.0-aap"

        // The ESP JIT needs an x86-64 or AArch64 backend; no 32-bit ARM.
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_shared",
                    "-DJE8086_BUILD_TESTS=OFF",
                    "-DBUILD_TESTING=OFF"
                )
            }
        }
    }

    buildFeatures {
        prefab = true
    }

    externalNativeBuild {
        cmake {
            version = "3.31.5"
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    packaging {
        jniLibs {
            // aap-core is built with c++_shared; keep one copy (see aap-core common.gradle).
            excludes += setOf("**/libc++_shared.so")
        }
    }
}

dependencies {
    implementation("org.androidaudioplugin:androidaudioplugin:0.12.3")
}

