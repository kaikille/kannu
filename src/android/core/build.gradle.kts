plugins {
    alias(libs.plugins.android.library)
}

android {
    namespace = "app.kannu.core"
    compileSdk { version = release(37) { minorApiLevel = 1 } }
    defaultConfig {
        minSdk = 26
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }
    buildFeatures { buildConfig = true }
    testOptions {
        targetSdk = 37
        // Only Android's log is called by what the unit tests run.
        unitTests.isReturnDefaultValues = true
    }
}

kotlin.compilerOptions { allWarningsAsErrors = true }

dependencies {
    api(project(":marmotkit"))
    implementation(variantOf(libs.webrtc) { artifactType("aar") })
    api(platform(libs.compose.bom))
    api(libs.compose.runtime)
    implementation(libs.androidx.core)
    implementation(libs.kotlinx.serialization.json)

    testImplementation(project(":testing"))
    testImplementation(libs.junit)
    testImplementation(libs.kotlinx.coroutines.test)

    androidTestImplementation(project(":testing"))
    androidTestImplementation(libs.androidx.test.ext.junit)
    androidTestImplementation(libs.androidx.test.runner)
}
