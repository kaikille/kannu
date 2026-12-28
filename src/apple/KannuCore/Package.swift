// swift-tools-version:6.0
import PackageDescription

// The two binaries, Sources/MarmotKit/MarmotKit.swift, Sources/MarmotKit/PrivacyInfo.xcprivacy
// and MDK's MIT licence in Sources/MarmotKit/LICENSE come from one MarmotKit release.
// src/apple/scripts/sync-marmotkit.sh updates them together.
let marmotKitVersion = "0.21.0"
let marmotKitChecksumIOS = "df388b87f57490eaae2b9cbd1d8ffd7fea9a4fe9ae4101ef0f902571ced83668"
let marmotKitChecksumMacOS = "0012fdd749e734169e1aa0bec69a1476544d4900c6e3bf155b005f5fd28afc3d"
let marmotKitRelease = "https://github.com/marmot-protocol/mdk/releases/download/marmotkit-v\(marmotKitVersion)"

// WebRTC as livekit/webrtc-xcframework builds it: one dynamic framework for iPhone and Mac, its
// classes prefixed LKRTC. src/docs/design.md says why this build; only Calls/WebRTCCallEngine.swift
// imports it.
let webRTCVersion = "150.7871.10"
let webRTCChecksum = "8a521ec9ce843b143310c92260077717d3ddb4df82c21f3d99da92c455b7dd60"

// MapLibre draws the live map, with a release of its own for each platform. The dynamic framework
// alone, never the static archive, which would bring a second SQLite beside MarmotKit's encrypted
// one: src/docs/map.md, "Drawing the map". Only the app's MapCanvas.swift imports it.
let mapLibreReleases = "https://github.com/maplibre/maplibre-native/releases/download"
let mapLibreVersionIOS = "7.1.0"
let mapLibreChecksumIOS = "a1b648c78f3a226fbf3c615da67a1abcafa793f7f66cf9835c51808499647e6b"
let mapLibreVersionMacOS = "7.0.0"
let mapLibreChecksumMacOS = "0379312ae349e362c2a70a65e69963fc61440c40387b8c98bd06040b013fcd3e"

let package = Package(
    name: "KannuCore",
    platforms: [
        .iOS(.v18),
        .macOS(.v15),
    ],
    products: [
        .library(name: "KannuCore", targets: ["KannuCore"]),
        // MapLibre for the app alone. The Mac's framework starts only once the app's build has mended
        // it, see src/apple/scripts/mend-maplibre.sh, so no test and no tool may link it.
        .library(name: "KannuMapLibre", targets: ["KannuMapLibre"]),
        // One person in a call, without a window, for src/call-lab. No part of the app.
        .executable(name: "kannu-peer", targets: ["KannuPeer"]),
    ],
    dependencies: [
        // secp256k1 keys and BIP-340 signatures for guest rooms: bitcoin-core's libsecp256k1
        // behind Swift, under the MIT licence. Only GuestRooms/GuestRoomCrypto.swift imports it.
        .package(url: "https://github.com/21-DOT-DEV/swift-secp256k1", exact: "0.25.1")
    ],
    targets: [
        .binaryTarget(
            name: "MarmotKitFFI",
            url: "\(marmotKitRelease)/MarmotKitFFI-\(marmotKitVersion).xcframework.zip",
            checksum: marmotKitChecksumIOS
        ),
        .binaryTarget(
            name: "MarmotKitFFIMacOS",
            url: "\(marmotKitRelease)/MarmotKitFFI-macos-\(marmotKitVersion).xcframework.zip",
            checksum: marmotKitChecksumMacOS
        ),
        .binaryTarget(
            name: "LiveKitWebRTC",
            url: "https://github.com/livekit/webrtc-xcframework/releases/download/\(webRTCVersion)/LiveKitWebRTC.xcframework.zip",
            checksum: webRTCChecksum
        ),
        .binaryTarget(
            name: "MapLibre",
            url: "\(mapLibreReleases)/ios-v\(mapLibreVersionIOS)/MapLibre.dynamic.xcframework.zip",
            checksum: mapLibreChecksumIOS
        ),
        .binaryTarget(
            name: "MapLibreMacOS",
            url: "\(mapLibreReleases)/macos-v\(mapLibreVersionMacOS)/MapLibre.dynamic.xcframework.zip",
            checksum: mapLibreChecksumMacOS
        ),
        .target(
            name: "MarmotKit",
            dependencies: [
                .target(name: "MarmotKitFFI", condition: .when(platforms: [.iOS])),
                .target(name: "MarmotKitFFIMacOS", condition: .when(platforms: [.macOS])),
            ],
            exclude: ["LICENSE"],
            resources: [.copy("PrivacyInfo.xcprivacy")],
            // The generated bindings keep file-scope mutable globals that Swift 6 rejects.
            swiftSettings: [.swiftLanguageMode(.v5)],
            linkerSettings: [
                .linkedFramework("Security", .when(platforms: [.macOS])),
                .linkedFramework("SystemConfiguration", .when(platforms: [.macOS])),
            ]
        ),
        // WebRTC's own speech detector, compiled from its source, since the framework above keeps it
        // to itself. Everything under webrtc/ is copied by src/apple/scripts/sync-speech-detector.sh.
        .target(
            name: "SpeechDetector",
            exclude: [
                "webrtc/LICENSE", "webrtc/PATENTS", "webrtc/third_party/pffft/LICENSE",
                "webrtc/third_party/rnnoise/COPYING",
            ],
            cSettings: [
                .headerSearchPath("stand-ins"),
                .headerSearchPath("webrtc"),
                .define("WEBRTC_HAS_NEON"),
                .define("NDEBUG", .when(configuration: .release)),
                // Debug builds too, where it would otherwise take many times as long in every call.
                .unsafeFlags(["-O2"], .when(configuration: .debug)),
            ]
        ),
        .target(
            name: "KannuCore",
            dependencies: [
                "MarmotKit", "LiveKitWebRTC", "SpeechDetector", .product(name: "P256K", package: "swift-secp256k1"),
            ]),
        .target(
            name: "KannuMapLibre",
            dependencies: [
                .target(name: "MapLibre", condition: .when(platforms: [.iOS])),
                .target(name: "MapLibreMacOS", condition: .when(platforms: [.macOS])),
            ]),
        .target(name: "KannuTesting", dependencies: ["MarmotKit"]),
        .executableTarget(name: "KannuPeer", dependencies: ["KannuCore", "KannuTesting"]),
        .testTarget(name: "KannuCoreTests", dependencies: ["KannuCore", "KannuTesting"]),
    ],
    cxxLanguageStandard: .cxx20
)
