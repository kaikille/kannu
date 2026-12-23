pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode = RepositoriesMode.FAIL_ON_PROJECT_REPOS
    repositories {
        // MarmotKit and WebRTC come from their GitHub releases. Their checksums stand with every
        // other dependency's in gradle/verification-metadata.xml.
        exclusiveContent {
            forRepository {
                ivy {
                    name = "mdk"
                    url = uri("https://github.com/marmot-protocol/mdk/releases/download")
                    patternLayout { artifact("marmotkit-v[revision]/[artifact]-[revision].[ext]") }
                    metadataSources { artifact() }
                }
            }
            filter { includeGroup("org.marmot-protocol.mdk") }
        }
        exclusiveContent {
            forRepository {
                ivy {
                    name = "webrtc"
                    url = uri("https://github.com/webrtc-sdk/android/releases/download")
                    patternLayout { artifact("v[revision]/[artifact].[ext]") }
                    metadataSources { artifact() }
                }
            }
            filter { includeGroup("webrtc-sdk.android") }
        }
        google()
        mavenCentral()
    }
}

rootProject.name = "kannu"
include(":marmotkit", ":core", ":testing", ":app")
