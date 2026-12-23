plugins {
    alias(libs.plugins.android.library)
}

android {
    namespace = "app.kannu.testing"
    compileSdk { version = release(37) { minorApiLevel = 1 } }
    defaultConfig { minSdk = 26 }
}

kotlin.compilerOptions { allWarningsAsErrors = true }

dependencies {
    api(project(":core"))
}
