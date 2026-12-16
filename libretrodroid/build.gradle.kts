import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    // Version provided by the including build (standalone: see the root build.gradle.kts).
    id("com.android.library")
}

android {
    namespace = "com.swordfish.libretrodroid"
    compileSdk = 36
    ndkVersion = "27.1.12297006"

    defaultConfig {
        minSdk = 21
        consumerProguardFiles("consumer-rules.pro")

        externalNativeBuild {
            cmake {
                arguments += "-DANDROID_STL=c++_static"
            }
        }

        // Override with -Plibretrodroid.abis=arm64-v8a,armeabi-v7a,x86_64 if needed.
        val abis = (project.findProperty("libretrodroid.abis") as String?) ?: "arm64-v8a"
        ndk { abiFilters += abis.split(",").map { it.trim() } }
    }

    externalNativeBuild {
        cmake {
            version = "3.22.1"
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    lint {
        // Legacy code (OnLifecycleEvent, GlobalScope...) is cleaned up progressively.
        abortOnError = false
    }
}

kotlin {
    compilerOptions { jvmTarget.set(JvmTarget.JVM_17) }
}

dependencies {
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.11.1")
}
