import javax.inject.Inject

plugins {
    alias(libs.plugins.android.library)
}

// Unpacks MarmotKit's generated Kotlin and its libraries for the two ABIs the app runs on. Nothing
// of it is committed, and nothing is edited.
abstract class UnpackMarmotKit @Inject constructor(
    private val archives: ArchiveOperations,
    private val files: FileSystemOperations,
) : DefaultTask() {
    @get:InputFiles
    @get:PathSensitive(PathSensitivity.NONE)
    abstract val archive: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val kotlin: DirectoryProperty

    @get:OutputDirectory
    abstract val jniLibs: DirectoryProperty

    @TaskAction
    fun unpack() {
        unpack("*/kotlin/**", kotlin)
        unpack("*/jniLibs/arm64-v8a/*", jniLibs)
        unpack("*/jniLibs/x86_64/*", jniLibs)
    }

    private fun unpack(pattern: String, into: DirectoryProperty) = files.copy {
        from(archives.zipTree(archive.singleFile)) { include(pattern) }
        eachFile { relativePath = RelativePath(true, *relativePath.segments.drop(2).toTypedArray()) }
        includeEmptyDirs = false
        into(into)
    }
}

val marmotkit = configurations.create("marmotkit") { isCanBeConsumed = false }

val unpackMarmotKit = tasks.register<UnpackMarmotKit>("unpackMarmotKit") {
    archive.from(marmotkit)
}

android {
    namespace = "app.kannu.marmotkit"
    compileSdk { version = release(37) { minorApiLevel = 1 } }
    defaultConfig { minSdk = 26 }
    lint { ignoreTestSources = true }
}

androidComponents.onVariants { variant ->
    variant.sources.kotlin?.addGeneratedSourceDirectory(unpackMarmotKit, UnpackMarmotKit::kotlin)
    variant.sources.jniLibs?.addGeneratedSourceDirectory(unpackMarmotKit, UnpackMarmotKit::jniLibs)
}

kotlin.compilerOptions { suppressWarnings = true }

dependencies {
    marmotkit(variantOf(libs.marmotkit.android) { artifactType("zip") })
    implementation(variantOf(libs.jna) { artifactType("aar") })
    implementation(libs.androidx.annotation)
    api(libs.kotlinx.coroutines.android)
}
