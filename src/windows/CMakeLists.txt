# The Windows app's library, call engine and tests, built with Visual Studio's compiler. The
# library is the Linux app's kannu_core, from src/linux/core, with Windows' own cryptography.
cmake_minimum_required(VERSION 3.28)
project(kannu_windows VERSION 0.1.0 LANGUAGES C CXX)

if(NOT MSVC)
  message(FATAL_ERROR "The Windows build needs Visual Studio's compiler")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

set(_linux "${CMAKE_CURRENT_SOURCE_DIR}/../linux")
set(KANNU_DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build/deps" CACHE PATH
    "Where downloaded dependencies are kept")
# Windows 10 1809, the oldest the Windows App SDK runs on. CNG's algorithm handles need 1507.
add_compile_definitions(_WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000006 WIN32_LEAN_AND_MEAN NOMINMAX
  UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
add_compile_options(/utf-8 /permissive- /Zc:__cplusplus)

# Marmot C of the MDK release src/linux/CMakeLists.txt pins, which MDK does not build for
# Windows: build-marmot-c.sh builds it from MDK's source on Linux and puts marmot.h,
# marmot_c.lib, marmot_c.dll and libunwind.dll in one folder.
set(KANNU_MARMOT_C_DIR "${KANNU_DEPS_DIR}/marmot-c-windows-0.21.0" CACHE PATH
    "Marmot C for Windows, from build-marmot-c.sh")
if(NOT EXISTS "${KANNU_MARMOT_C_DIR}/lib/marmot_c.lib")
  message(FATAL_ERROR "No marmot_c.lib under ${KANNU_MARMOT_C_DIR}: run build-marmot-c.sh")
endif()
add_library(marmot_c SHARED IMPORTED)
set_target_properties(marmot_c PROPERTIES
  IMPORTED_IMPLIB "${KANNU_MARMOT_C_DIR}/lib/marmot_c.lib"
  IMPORTED_LOCATION "${KANNU_MARMOT_C_DIR}/bin/marmot_c.dll"
  INTERFACE_INCLUDE_DIRECTORIES "${KANNU_MARMOT_C_DIR}/include")
set(KANNU_RUNTIME_DLLS "${KANNU_MARMOT_C_DIR}/bin/marmot_c.dll"
  "${KANNU_MARMOT_C_DIR}/bin/libunwind.dll")

# LiveKit's build of WebRTC M150 for Windows, of the release the Linux app pins, by the checksum
# GitHub lists for the archive.
set(KANNU_WEBRTC_RELEASE webrtc-a6e4448)
set(KANNU_WEBRTC_SHA256 464c2aff2ff84f78e08c205a21cff82ef093a2532cf0bd800bb34347a0f0360c)
set(_webrtc_name "webrtc-win-x64-release.zip")
set(_webrtc_zip "${KANNU_DEPS_DIR}/${_webrtc_name}")
set(KANNU_WEBRTC_DIR "${KANNU_DEPS_DIR}/webrtc/win-x64-release")
if(NOT EXISTS "${KANNU_WEBRTC_DIR}/lib/webrtc.lib")
  message(STATUS "Downloading ${_webrtc_name}, 114 MB")
  file(DOWNLOAD
    "https://github.com/livekit/rust-sdks/releases/download/${KANNU_WEBRTC_RELEASE}/${_webrtc_name}"
    "${_webrtc_zip}" EXPECTED_HASH SHA256=${KANNU_WEBRTC_SHA256} STATUS _status)
  list(GET _status 0 _code)
  if(NOT _code EQUAL 0)
    message(FATAL_ERROR "Downloading WebRTC failed: ${_status}")
  endif()
  file(ARCHIVE_EXTRACT INPUT "${_webrtc_zip}" DESTINATION "${KANNU_DEPS_DIR}/webrtc")
endif()

# kannu_webrtc.dll: the call engine, sealed as libkannu_webrtc.so is on Linux. webrtc.lib is
# built with the static C runtime and without exceptions, so the engine is too, and only the C
# functions of kannu_webrtc.h leave it.
set(_include "${KANNU_WEBRTC_DIR}/include")
set(_engine "${_linux}/webrtc")
function(kannu_link_webrtc _target)
  target_include_directories(${_target} PRIVATE "${_engine}/src" "${_engine}/include")
  target_include_directories(${_target} SYSTEM PRIVATE "${_include}"
    "${_include}/out-x64-release/gen" "${_include}/third_party/abseil-cpp"
    "${_include}/third_party/libyuv/include")
  set_target_properties(${_target} PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreaded)
  # The defines that change the layout of WebRTC's types are its own, from webrtc.ninja.
  target_compile_definitions(${_target} PRIVATE KANNU_WEBRTC_BUILD WEBRTC_WIN
    RTC_ENABLE_WIN_WGC NDEBUG _HAS_EXCEPTIONS=0 ABSL_ALLOCATOR_NOTHROW=1
    _ENABLE_EXTENDED_ALIGNED_STORAGE)
  target_compile_options(${_target} PRIVATE /W3 /wd4100 /EHs-c-)
  target_link_libraries(${_target} PRIVATE "${KANNU_WEBRTC_DIR}/lib/webrtc.lib" winmm ws2_32
    secur32 iphlpapi crypt32 bcrypt ncrypt strmiids msdmo dmoguids wmcodecdspuuid d3d11 dxgi
    dwmapi shcore user32 gdi32 ole32 oleaut32 advapi32 shell32 uuid windowsapp)
endfunction()
add_library(kannu_webrtc SHARED "${_engine}/src/call_engine.cc" "${_engine}/src/screen.cc"
  "${_engine}/src/silent_audio_device.cc")
target_include_directories(kannu_webrtc PUBLIC "${_engine}/include")
kannu_link_webrtc(kannu_webrtc)

# Bitcoin Core's libsecp256k1, as src/linux/CMakeLists.txt pins it.
set(KANNU_SECP256K1_VERSION 0.7.1)
set(KANNU_SECP256K1_SHA256 958f204dbafc117e73a2604285dc2eb2a5128344d3499c114dcba5de54cb7a9e)
set(_secp_name "secp256k1-${KANNU_SECP256K1_VERSION}.tar.gz")
set(_secp_archive "${KANNU_DEPS_DIR}/${_secp_name}")
set(KANNU_SECP256K1_DIR "${KANNU_DEPS_DIR}/secp256k1/secp256k1-${KANNU_SECP256K1_VERSION}")
if(NOT EXISTS "${KANNU_SECP256K1_DIR}/include/secp256k1_schnorrsig.h")
  message(STATUS "Downloading ${_secp_name}, 2 MB")
  file(DOWNLOAD
    "https://github.com/bitcoin-core/secp256k1/archive/refs/tags/v${KANNU_SECP256K1_VERSION}.tar.gz"
    "${_secp_archive}" EXPECTED_HASH SHA256=${KANNU_SECP256K1_SHA256} STATUS _status)
  list(GET _status 0 _code)
  if(NOT _code EQUAL 0)
    message(FATAL_ERROR "Downloading libsecp256k1 failed: ${_status}")
  endif()
  file(ARCHIVE_EXTRACT INPUT "${_secp_archive}" DESTINATION "${KANNU_DEPS_DIR}/secp256k1")
endif()
set(SECP256K1_ENABLE_MODULE_EXTRAKEYS ON)
set(SECP256K1_ENABLE_MODULE_SCHNORRSIG ON)
foreach(_off ECDH RECOVERY MUSIG ELLSWIFT)
  set(SECP256K1_ENABLE_MODULE_${_off} OFF)
endforeach()
foreach(_off BENCHMARK TESTS EXHAUSTIVE_TESTS CTIME_TESTS EXAMPLES)
  set(SECP256K1_BUILD_${_off} OFF)
endforeach()
set(SECP256K1_INSTALL OFF)
add_subdirectory("${KANNU_SECP256K1_DIR}" "${CMAKE_BINARY_DIR}/secp256k1" EXCLUDE_FROM_ALL SYSTEM)

# Everything that is not a view, as on Linux, with no screen capture of its own yet.
set(_core "${_linux}/core")
add_library(kannu_core STATIC
  ${_core}/src/call_log.cpp
  ${_core}/src/call_signal.cpp
  ${_core}/src/chat_writing.cpp
  ${_core}/src/configuration.cpp
  ${_core}/src/guest_crypto_windows.cpp
  ${_core}/src/guest_room.cpp
  ${_core}/src/guest_room_call.cpp
  ${_core}/src/guest_rooms.cpp
  ${_core}/src/guest_signal.cpp
  ${_core}/src/json.cpp
  ${_core}/src/location_share_store.cpp
  ${_core}/src/location_shares.cpp
  ${_core}/src/location_signal.cpp
  ${_core}/src/kannu_client.cpp
  ${_core}/src/map_people.cpp
  ${_core}/src/map_picture_store.cpp
  ${_core}/src/map_place.cpp
  ${_core}/src/mapping.cpp
  ${_core}/src/message_history.cpp
  ${_core}/src/message_text.cpp
  ${_core}/src/microphone_test.cpp
  ${_core}/src/picture_zoom.cpp
  ${_core}/src/voice_room.cpp
  ${_core}/src/webrtc_call_engine.cpp
  ${_core}/src/wipe.cpp)
target_include_directories(kannu_core PUBLIC ${_core}/include PRIVATE ${_core}/src)
target_link_libraries(kannu_core PRIVATE marmot_c kannu_webrtc secp256k1 bcrypt)
target_compile_options(kannu_core PRIVATE /W4)

add_library(kannu_testing STATIC ${_core}/testing/fake_chat_service.cpp)
target_include_directories(kannu_testing PUBLIC ${_core}/testing)
target_link_libraries(kannu_testing PUBLIC kannu_core)

# One model per screen over ChatService, in plain C++, which the WinUI views bind to.
add_library(kannu_win_models STATIC
  models/src/audio_devices_model.cpp
  models/src/call_choices_model.cpp
  models/src/chat_models.cpp
  models/src/credential_share_store.cpp
  models/src/group_models.cpp
  models/src/guest_rooms_model.cpp
  models/src/location_map_model.cpp
  models/src/location_shares_model.cpp
  models/src/map_ground.cpp
  models/src/map_pictures.cpp
  models/src/microphone_model.cpp
  models/src/relay_guest_room_transport.cpp
  models/src/relay_position_transport.cpp
  models/src/screen_feed.cpp
  models/src/session_model.cpp
  models/src/sign_in_model.cpp
  models/src/sign_out_models.cpp
  models/src/talk_keys.cpp
  models/src/view_model.cpp
  models/src/voice_room_model.cpp
  models/src/wic_picture_decoder.cpp
  models/src/win_http.cpp
  models/src/win_http_picture_fetcher.cpp
  models/src/win_http_relay_socket.cpp)
target_include_directories(kannu_win_models PUBLIC models/include)
target_link_libraries(kannu_win_models PUBLIC kannu_core
  PRIVATE winhttp windowscodecs ole32 advapi32)
target_compile_options(kannu_win_models PRIVATE /W4)

# What the WinUI app in app/ builds on, for its MSBuild project to import: the libraries, the
# DLLs that go beside Kannu.exe, and the icon, made from the Mac app's pictures.
add_executable(kannu_make_icon tools/make-icon.cpp)
set(_icons "${CMAKE_CURRENT_SOURCE_DIR}/../apple/Kannu/Assets.xcassets/AppIcon.appiconset")
set(_app_icons "${_icons}/icon-mac-16@1x.png" "${_icons}/icon-mac-32@1x.png"
  "${_icons}/icon-mac-32@2x.png" "${_icons}/icon-mac-128@1x.png" "${_icons}/icon-mac-256@1x.png")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/kannu.ico"
  COMMAND kannu_make_icon "${CMAKE_BINARY_DIR}/kannu.ico" ${_app_icons}
  DEPENDS kannu_make_icon ${_app_icons})
add_custom_target(kannu_app_icon ALL DEPENDS "${CMAKE_BINARY_DIR}/kannu.ico")

# The MSIX package's logos, scaled from the Mac app's 512-pixel picture. The taskbar and the
# Start menu take the unplated sizes of Square44x44Logo, and draw any other on a coloured plate.
add_executable(kannu_scale_picture tools/scale-picture.cpp)
target_link_libraries(kannu_scale_picture PRIVATE windowscodecs ole32)
set(_logo_source "${_icons}/icon-mac-512@1x.png")
set(_logos "Square44x44Logo.scale-100 44" "Square44x44Logo.scale-200 88"
  "Square44x44Logo.targetsize-16_altform-unplated 16"
  "Square44x44Logo.targetsize-24_altform-unplated 24"
  "Square44x44Logo.targetsize-32_altform-unplated 32"
  "Square44x44Logo.targetsize-48_altform-unplated 48"
  "Square44x44Logo.targetsize-256_altform-unplated 256"
  "Square150x150Logo.scale-100 150" "Square150x150Logo.scale-200 300"
  "StoreLogo.scale-100 50" "StoreLogo.scale-200 100")
set(_logo_files)
foreach(_logo IN LISTS _logos)
  separate_arguments(_logo)
  list(GET _logo 0 _name)
  list(GET _logo 1 _size)
  set(_file "${CMAKE_BINARY_DIR}/package-logos/${_name}.png")
  add_custom_command(OUTPUT "${_file}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/package-logos"
    COMMAND kannu_scale_picture "${_logo_source}" "${_file}" ${_size}
    DEPENDS kannu_scale_picture "${_logo_source}")
  list(APPEND _logo_files "${_file}")
endforeach()
add_custom_target(kannu_package_logos ALL DEPENDS ${_logo_files})

set(_app_includes "${CMAKE_CURRENT_SOURCE_DIR}/models/include" "${_core}/include"
  "${_linux}/webrtc/include")
set(_app_libraries "$<TARGET_LINKER_FILE:kannu_win_models>" "$<TARGET_LINKER_FILE:kannu_core>"
  "$<TARGET_LINKER_FILE:secp256k1>" "$<TARGET_LINKER_FILE:kannu_webrtc>"
  "${KANNU_MARMOT_C_DIR}/lib/marmot_c.lib" bcrypt.lib winhttp.lib
  windowscodecs.lib ole32.lib advapi32.lib)
# Kannu.exe loads the Visual C++ runtime, which goes beside it too, so the folder runs on a
# Windows without the runtime installed.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
include(InstallRequiredSystemLibraries)
if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
  message(FATAL_ERROR "InstallRequiredSystemLibraries found no Visual C++ runtime")
endif()
set(_app_dlls ${KANNU_RUNTIME_DLLS} "$<TARGET_FILE:kannu_webrtc>"
  ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS})
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/kannu-app.props" CONTENT
"<?xml version=\"1.0\" encoding=\"utf-8\"?>
<Project xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">
  <ItemDefinitionGroup>
    <ClCompile>
      <AdditionalIncludeDirectories>${_app_includes};%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
    </ClCompile>
    <Link>
      <AdditionalDependencies>${_app_libraries};%(AdditionalDependencies)</AdditionalDependencies>
    </Link>
  </ItemDefinitionGroup>
  <ItemGroup>
    <KannuLibrary Include=\"${_app_dlls}\" />
    <KannuPackageLogo Include=\"${_logo_files}\" />
  </ItemGroup>
</Project>
")

option(KANNU_BUILD_TESTS "Build the tests of kannu_core" ON)
if(KANNU_BUILD_TESTS)
  enable_testing()
  # GoogleTest's latest release, pinned by the SHA-256 of the source archive of its tag.
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
    DOWNLOAD_DIR "${KANNU_DEPS_DIR}/googletest"
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  include(GoogleTest)

  # Marmot C and the engine load from beside the tests.
  add_custom_target(kannu_runtime_dlls
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${KANNU_RUNTIME_DLLS}
      "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")

  set(_tests "${_core}/tests")
  add_executable(kannu_core_tests
    ${_tests}/audio_devices_tests.cpp
    ${_tests}/call_log_tests.cpp
    ${_tests}/chat_writing_tests.cpp
    ${_tests}/client_tests.cpp
    ${_tests}/configuration_tests.cpp
    ${_tests}/connection_watch_tests.cpp
    ${_tests}/guest_room_call_tests.cpp
    ${_tests}/guest_room_tests.cpp
    ${_tests}/guest_rooms_tests.cpp
    ${_tests}/json_tests.cpp
    ${_tests}/location_share_store_tests.cpp
    ${_tests}/location_shares_tests.cpp
    ${_tests}/location_signal_tests.cpp
    ${_tests}/map_people_tests.cpp
    ${_tests}/map_picture_store_tests.cpp
    ${_tests}/map_place_tests.cpp
    ${_tests}/mapping_tests.cpp
    ${_tests}/message_history_tests.cpp
    ${_tests}/message_text_tests.cpp
    ${_tests}/microphone_test_tests.cpp
    ${_tests}/relay_proof_tests.cpp
    ${_tests}/screen_place_tests.cpp
    ${_tests}/voice_room_tests.cpp)
  target_include_directories(kannu_core_tests PRIVATE ${_core}/src ${_tests})
  target_link_libraries(kannu_core_tests PRIVATE kannu_core kannu_testing marmot_c
    GTest::gtest_main)
  add_dependencies(kannu_core_tests kannu_runtime_dlls)
  gtest_discover_tests(kannu_core_tests DISCOVERY_MODE PRE_TEST)

  # Real WebRTC between engines in one process: no sound device, loopback addresses only, no
  # STUN server.
  add_executable(kannu_call_tests ${_tests}/webrtc_call_engine_tests.cpp)
  target_link_libraries(kannu_call_tests PRIVATE kannu_core kannu_testing GTest::gtest_main)
  add_dependencies(kannu_call_tests kannu_runtime_dlls)
  gtest_discover_tests(kannu_call_tests DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 120)

  # What never leaves the engine, but for the choice of devices, whose tests need PulseAudio's
  # names.
  add_executable(sound_processing_tests "${_engine}/tests/sound_processing_tests.cc")
  add_executable(vp8_encoder_tests "${_engine}/tests/vp8_encoder_tests.cc")
  add_executable(screen_tests "${_engine}/tests/screen_tests.cc" "${_engine}/src/screen.cc")
  kannu_link_webrtc(sound_processing_tests)
  kannu_link_webrtc(vp8_encoder_tests)
  kannu_link_webrtc(screen_tests)
  add_test(NAME SoundProcessing COMMAND sound_processing_tests)
  add_test(NAME Vp8Encoder COMMAND vp8_encoder_tests)
  add_test(NAME Screen COMMAND screen_tests)

  # One person in a call, without a window, for src/call-lab. No test of ctest's: it needs a relay
  # and another peer.
  add_executable(kannu-peer ${_tests}/call_peer.cpp)
  target_link_libraries(kannu-peer PRIVATE kannu_core)
  add_dependencies(kannu-peer kannu_runtime_dlls)

  # Runs only with KANNU_RELAY_TESTS=1; skipped otherwise.
  add_executable(kannu_relay_tests
    ${_tests}/location_relay_tests.cpp
    ${_tests}/relay_tests.cpp)
  target_include_directories(kannu_relay_tests PRIVATE ${_tests})
  target_link_libraries(kannu_relay_tests PRIVATE kannu_core kannu_testing marmot_c
    GTest::gtest_main)
  add_dependencies(kannu_relay_tests kannu_runtime_dlls)
  gtest_discover_tests(kannu_relay_tests DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 300)

  add_executable(kannu_win_model_tests
    models/tests/audio_devices_tests.cpp
    models/tests/call_choices_tests.cpp
    models/tests/chat_tests.cpp
    models/tests/credential_share_store_tests.cpp
    models/tests/group_tests.cpp
    models/tests/guest_rooms_tests.cpp
    models/tests/location_map_tests.cpp
    models/tests/map_ground_tests.cpp
    models/tests/map_pictures_tests.cpp
    models/tests/relay_position_transport_tests.cpp
    models/tests/relay_transport_tests.cpp
    models/tests/session_tests.cpp
    models/tests/sign_out_tests.cpp
    models/tests/talk_keys_tests.cpp
    models/tests/voice_room_tests.cpp
    models/tests/wic_picture_decoder_tests.cpp
    models/tests/win_http_picture_fetcher_tests.cpp
    models/tests/win_http_relay_socket_tests.cpp)
  target_include_directories(kannu_win_model_tests PRIVATE models/tests ${_tests})
  target_link_libraries(kannu_win_model_tests PRIVATE kannu_win_models kannu_testing
    GTest::gtest_main bcrypt crypt32 ws2_32)
  add_dependencies(kannu_win_model_tests kannu_runtime_dlls)
  gtest_discover_tests(kannu_win_model_tests DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 300)
endif()
