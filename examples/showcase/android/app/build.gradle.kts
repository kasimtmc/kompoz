plugins {
    id("com.android.application")
}

// The showcase on Android. The native code (the library and the showcase's sources, built by the root
// CMakeLists.txt as libmain.so), Kompoz's Java side (platform/android/java) and the bundled fonts
// come from the repository root, shared with the desktop build. Run scripts/fetch-deps.sh once before
// building.
val kompozRoot: File = rootProject.file("../../..")
val exampleDir: File = rootProject.file("..")

android {
    namespace = "dev.kompoz.showcase"
    compileSdk {
        version = release(36)
    }
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = "dev.kompoz.showcase"
        minSdk = 24
        targetSdk = 36
        versionCode = 2
        versionName = "0.1.1"
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")  // phones + emulator
        }
        externalNativeBuild {
            cmake {
                // Optimized native code in debug builds too: -O0 makes every frame several times
                // slower (scrolling stutters); RelWithDebInfo keeps the symbols for debugging.
                arguments += listOf("-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=RelWithDebInfo")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = File(kompozRoot, "CMakeLists.txt")
            version = "4.1.2"
        }
    }

    sourceSets["main"].java.srcDir(File(kompozRoot, "platform/android/java"))
    // The video player's engine (Media3's ExoPlayer; its libraries below): an app without videos leaves it out.
    sourceSets["main"].java.srcDir(File(kompozRoot, "platform/android/java-media3"))
    // The system's media controls (MediaSessionEffect: Media3's MediaSession; media3-session below).
    sourceSets["main"].java.srcDir(File(kompozRoot, "platform/android/java-media3-session"))
    sourceSets["main"].assets.srcDir(File(kompozRoot, "assets"))  // the framework's fonts
    sourceSets["main"].assets.srcDir(File(exampleDir, "assets"))  // the showcase's images

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

dependencies {
    // The video player (VideoPlayerSurface): ExoPlayer, the network's media kept on disk (CacheConfig).
    implementation("androidx.media3:media3-exoplayer:1.11.1")
    implementation("androidx.media3:media3-datasource:1.11.1")
    implementation("androidx.media3:media3-database:1.11.1")
    // Its streaming formats (as Nucleus's media-hls, media-dash, media-smoothstreaming): ExoPlayer finds them.
    implementation("androidx.media3:media3-exoplayer-hls:1.11.1")
    implementation("androidx.media3:media3-exoplayer-dash:1.11.1")
    implementation("androidx.media3:media3-exoplayer-smoothstreaming:1.11.1")
    // The system's media controls (as Nucleus's media-session).
    implementation("androidx.media3:media3-session:1.11.1")
}
