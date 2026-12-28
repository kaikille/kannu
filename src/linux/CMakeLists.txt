cmake_minimum_required(VERSION 3.28)
project(kannu VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(KANNU_BUILD_TESTS "Build the tests" ON)

find_package(Threads REQUIRED)

# Marmot C from the MDK release the Apple app's MarmotKit comes from, pinned by the checksum of
# its archive. To move it, take both from the release's .sha256 and move MarmotKit with it.
set(KANNU_MARMOT_C_VERSION 0.21.0)
set(KANNU_MARMOT_C_SHA256 5f665925e7ec1ccd179fa92c262527f8f32e38ca735f89d357b3f5cdfe108910)
set(KANNU_DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build/deps" CACHE PATH
    "Where downloaded dependencies are kept")

set(_marmot_name "marmot-c-linux-x86_64-${KANNU_MARMOT_C_VERSION}.zip")
set(_marmot_zip "${KANNU_DEPS_DIR}/${_marmot_name}")
set(KANNU_MARMOT_C_DIR "${KANNU_DEPS_DIR}/marmot-c/marmot-c-${KANNU_MARMOT_C_VERSION}")
if(NOT EXISTS "${KANNU_MARMOT_C_DIR}/include/marmot.h")
  message(STATUS "Downloading ${_marmot_name}, 233 MB")
  set(_releases "https://github.com/marmot-protocol/mdk/releases/download")
  file(DOWNLOAD "${_releases}/marmotc-v${KANNU_MARMOT_C_VERSION}/${_marmot_name}"
    "${_marmot_zip}" EXPECTED_HASH SHA256=${KANNU_MARMOT_C_SHA256} STATUS _status)
  list(GET _status 0 _code)
  if(NOT _code EQUAL 0)
    message(FATAL_ERROR "Downloading Marmot C failed: ${_status}")
  endif()
  file(ARCHIVE_EXTRACT INPUT "${_marmot_zip}" DESTINATION "${KANNU_DEPS_DIR}/marmot-c")
endif()

# The library has no SONAME, so it is linked by name and found through the build's RPATH.
add_library(marmot_c SHARED IMPORTED)
set_target_properties(marmot_c PROPERTIES
  IMPORTED_LOCATION "${KANNU_MARMOT_C_DIR}/lib/libmarmot_c.so"
  IMPORTED_NO_SONAME TRUE
  INTERFACE_INCLUDE_DIRECTORIES "${KANNU_MARMOT_C_DIR}/include")

# LiveKit's build of WebRTC M150 for Linux, pinned by the checksum GitHub lists for the archive.
# The Apple app's build of the same branch is pinned in src/apple/KannuCore/Package.swift.
set(KANNU_WEBRTC_RELEASE webrtc-a6e4448)
set(KANNU_WEBRTC_SHA256 f132b5744dc5b3d0a4a5cf5e06b8331a0a71fc955e73901cacb9f0ca027031fa)
set(_webrtc_name "webrtc-linux-x64-release.zip")
set(_webrtc_zip "${KANNU_DEPS_DIR}/${_webrtc_name}")
set(KANNU_WEBRTC_DIR "${KANNU_DEPS_DIR}/webrtc/linux-x64-release")
if(NOT EXISTS "${KANNU_WEBRTC_DIR}/lib/libwebrtc.a")
  message(STATUS "Downloading ${_webrtc_name}, 156 MB")
  file(DOWNLOAD
    "https://github.com/livekit/rust-sdks/releases/download/${KANNU_WEBRTC_RELEASE}/${_webrtc_name}"
    "${_webrtc_zip}" EXPECTED_HASH SHA256=${KANNU_WEBRTC_SHA256} STATUS _status)
  list(GET _status 0 _code)
  if(NOT _code EQUAL 0)
    message(FATAL_ERROR "Downloading WebRTC failed: ${_status}")
  endif()
  file(ARCHIVE_EXTRACT INPUT "${_webrtc_zip}" DESTINATION "${KANNU_DEPS_DIR}/webrtc")
endif()

# WebRTC brings its own libc++, so the call engine is a project of its own, built with clang
# against that library and sealed in libkannu_webrtc.so, which exports C functions only. Every
# other target keeps the system's compiler and libstdc++. src/docs/design.md has the reasons.
include(ExternalProject)
if(POLICY CMP0225)
  cmake_policy(SET CMP0225 NEW)
endif()
find_program(KANNU_CLANGXX NAMES clang++ REQUIRED)
set(_webrtc_build "${CMAKE_BINARY_DIR}/kannu_webrtc")
ExternalProject_Add(kannu_webrtc_build
  SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/webrtc"
  BINARY_DIR "${_webrtc_build}"
  CMAKE_GENERATOR "${CMAKE_GENERATOR}"
  CMAKE_ARGS -DCMAKE_CXX_COMPILER=${KANNU_CLANGXX} -DCMAKE_BUILD_TYPE=Release
    -DKANNU_WEBRTC_DIR=${KANNU_WEBRTC_DIR} -DKANNU_BUILD_TESTS=${KANNU_BUILD_TESTS}
  BUILD_ALWAYS ON
  INSTALL_COMMAND ""
  BUILD_BYPRODUCTS "${_webrtc_build}/libkannu_webrtc.so")
add_library(kannu_webrtc SHARED IMPORTED)
set_target_properties(kannu_webrtc PROPERTIES
  IMPORTED_LOCATION "${_webrtc_build}/libkannu_webrtc.so"
  IMPORTED_SONAME "libkannu_webrtc.so"
  INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/webrtc/include")
add_dependencies(kannu_webrtc kannu_webrtc_build)

# Bitcoin Core's libsecp256k1 for a guest room's BIP-340 keys and signatures, as the Mac has it
# through swift-secp256k1. Built from the source archive of its release, pinned by the SHA-256
# that Homebrew's formula of the release lists, with only the two modules guest rooms use.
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

# The system's OpenSSL for PBKDF2, SHA-256 and AES-GCM.
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

# Everything that is not a view, as KannuCore is on the Mac.
add_library(kannu_core STATIC
  core/src/call_log.cpp
  core/src/call_signal.cpp
  core/src/chat_writing.cpp
  core/src/configuration.cpp
  core/src/guest_crypto_openssl.cpp
  core/src/guest_room.cpp
  core/src/guest_room_call.cpp
  core/src/guest_rooms.cpp
  core/src/guest_signal.cpp
  core/src/json.cpp
  core/src/kannu_client.cpp
  core/src/location_share_store.cpp
  core/src/location_shares.cpp
  core/src/location_signal.cpp
  core/src/map_people.cpp
  core/src/map_picture_store.cpp
  core/src/map_place.cpp
  core/src/mapping.cpp
  core/src/message_history.cpp
  core/src/message_text.cpp
  core/src/microphone_test.cpp
  core/src/picture_zoom.cpp
  core/src/portal_screen_source.cpp
  core/src/voice_room.cpp
  core/src/webrtc_call_engine.cpp
  core/src/wipe.cpp)
target_include_directories(kannu_core PUBLIC core/include PRIVATE core/src)
target_link_libraries(kannu_core PRIVATE marmot_c kannu_webrtc Threads::Threads secp256k1
  OpenSSL::Crypto)
target_compile_options(kannu_core PRIVATE -Wall -Wextra)

# A ChatService that answers from memory, a CallEngine that connects nothing and a screen source
# that draws its own pictures, for the tests and the pictures of the views.
add_library(kannu_testing STATIC core/testing/fake_chat_service.cpp)
target_include_directories(kannu_testing PUBLIC core/testing)
target_link_libraries(kannu_testing PUBLIC kannu_core Threads::Threads)

# The Qt layer: view models over ChatService, the QML views and the app. Everything above
# needs no Qt.
option(KANNU_BUILD_APP "Build the view models, the views and the kannu app" ON)
if(KANNU_BUILD_APP)
  find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Gui Network Qml Quick QuickControls2
    WebSockets Widgets)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
  qt_standard_project_setup(REQUIRES 6.8)
  set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml")

  # One QObject view model per screen, as the Swift ones in KannuCore's ViewModels.
  qt_add_library(kannu_models STATIC
    models/src/audio_devices_model.cpp
    models/src/background.h
    models/src/call_choices_model.cpp
    models/src/chat_list_model.cpp
    models/src/connection_model.cpp
    models/src/conversation_model.cpp
    models/src/group_models.cpp
    models/src/guest_rooms_model.cpp
    models/src/keyring_share_store.cpp
    models/src/location_map_model.cpp
    models/src/location_shares_model.cpp
    models/src/map_ground.cpp
    models/src/map_pictures.cpp
    models/src/microphone_model.cpp
    models/src/portal_talk_key.cpp
    models/src/relay_guest_room_transport.cpp
    models/src/relay_position_transport.cpp
    models/src/rows.cpp
    models/src/screen_zoom.cpp
    models/src/session_model.cpp
    models/src/sign_in_model.cpp
    models/src/sign_out_models.cpp
    models/src/view_model.cpp
    models/src/voice_room_model.cpp
    models/include/kannu/models/audio_devices_model.h
    models/include/kannu/models/call_choices_model.h
    models/include/kannu/models/chat_list_model.h
    models/include/kannu/models/connection_model.h
    models/include/kannu/models/conversation_model.h
    models/include/kannu/models/enums.h
    models/include/kannu/models/group_models.h
    models/include/kannu/models/guest_rooms_model.h
    models/include/kannu/models/keyring_share_store.h
    models/include/kannu/models/location_map_model.h
    models/include/kannu/models/location_shares_model.h
    models/include/kannu/models/map_ground.h
    models/include/kannu/models/map_pictures.h
    models/include/kannu/models/microphone_model.h
    models/include/kannu/models/portal_talk_key.h
    models/include/kannu/models/relay_guest_room_transport.h
    models/include/kannu/models/relay_position_transport.h
    models/include/kannu/models/room_calls.h
    models/include/kannu/models/rows.h
    models/include/kannu/models/screen_zoom.h
    models/include/kannu/models/session_model.h
    models/include/kannu/models/sign_in_model.h
    models/include/kannu/models/sign_out_models.h
    models/include/kannu/models/talk_key.h
    models/include/kannu/models/view_model.h
    models/include/kannu/models/voice_room_model.h)
  qt_add_qml_module(kannu_models URI Kannu.Models VERSION 1.0)
  # The generated type registration includes each header by its bare name.
  target_include_directories(kannu_models PUBLIC models/include
    PRIVATE models/src models/include/kannu/models)
  target_link_libraries(kannu_models PUBLIC kannu_core Qt6::Core Qt6::DBus Qt6::Gui Qt6::Qml
    Qt6::WebSockets PRIVATE Qt6::Network PkgConfig::LIBSECRET)
  target_compile_options(kannu_models PRIVATE -Wall -Wextra)

  # The QML views. No logic beyond bindings: every value comes from a view model.
  set_source_files_properties(views/Texts.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
  qt_add_library(kannu_views STATIC)
  qt_add_qml_module(kannu_views URI Kannu.Views VERSION 1.0
    QML_FILES
      views/Main.qml
      views/Texts.qml
      views/WelcomeView.qml
      views/SignInView.qml
      views/ChatsView.qml
      views/ChatListView.qml
      views/ConnectionLine.qml
      views/ConversationView.qml
      views/MemberEntrySection.qml
      views/NotAddedSection.qml
      views/NewGroupView.qml
      views/InviteView.qml
      views/ProfileView.qml
      views/SecretKeySection.qml
      views/SignOutView.qml
      views/MessagePage.qml
      views/ErrorDialog.qml
      views/ScrolledColumn.qml
      views/FocusFollower.qml
      views/KeyboardKeeper.qml
      views/PeopleList.qml
      views/TitleRow.qml
      views/RoomBar.qml
      views/VoiceRoomBar.qml
      views/VoiceRoomControls.qml
      views/MuteButton.qml
      views/DeafenButton.qml
      views/RoomPeople.qml
      views/HeardLabel.qml
      views/TalkingLine.qml
      views/TalkKeyButton.qml
      views/VolumeControl.qml
      views/SpeakingMark.qml
      views/PopupButton.qml
      views/ChoiceList.qml
      views/ShareSettingsButton.qml
      views/AudioDevicesButton.qml
      views/AudioDeviceChoice.qml
      views/CallChoiceSwitches.qml
      views/LabelledSlider.qml
      views/MicrophoneBar.qml
      views/MicrophoneTestRow.qml
      views/MissingDevices.qml
      views/ScreenWindow.qml
      views/SharedScreen.qml
      views/GuestRoomBar.qml
      views/GuestRoomControls.qml
      views/LeavingButton.qml
      views/MapPanel.qml
      views/PeopleMap.qml
      views/MapLink.qml
    SOURCES
      views/src/map_view.h
      views/src/map_view.cpp
      views/src/message_links.h
      views/src/message_links.cpp
      views/src/screen_view.h
      views/src/screen_view.cpp
    IMPORTS Kannu.Models)
  target_include_directories(kannu_views PRIVATE views/src)
  target_link_libraries(kannu_views PRIVATE kannu_models Qt6::Quick Qt6::QuickControls2)
  target_compile_options(kannu_views PRIVATE -Wall -Wextra)

  qt_add_executable(kannu app/main.cpp)
  target_link_libraries(kannu PRIVATE kannu_core kannu_models kannu_modelsplugin kannu_views
    kannu_viewsplugin Qt6::Widgets Qt6::Quick Qt6::QuickControls2)

  # An installed kannu finds its two libraries in lib/kannu beside it, so libmarmot_c.so, which
  # has no SONAME, stays out of every other program's library path.
  include(GNUInstallDirs)
  set(_kannu_libdir "${CMAKE_INSTALL_LIBDIR}/kannu")
  set_target_properties(kannu PROPERTIES INSTALL_RPATH "$ORIGIN/../${_kannu_libdir}")
  install(TARGETS kannu RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
  install(PROGRAMS "${KANNU_MARMOT_C_DIR}/lib/libmarmot_c.so" "${_webrtc_build}/libkannu_webrtc.so"
    DESTINATION "${_kannu_libdir}")
  configure_file(app/app.kannu.desktop.in app.kannu.desktop @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/app.kannu.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  set(_icons "${CMAKE_CURRENT_SOURCE_DIR}/../apple/Kannu/Assets.xcassets/AppIcon.appiconset")
  foreach(_icon 16:16@1x 32:32@1x 64:32@2x 128:128@1x 256:256@1x 512:512@1x)
    string(REPLACE ":" ";" _icon "${_icon}")
    list(GET _icon 0 _size)
    list(GET _icon 1 _mac_name)
    install(FILES "${_icons}/icon-mac-${_mac_name}.png" RENAME app.kannu.png
      DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_size}x${_size}/apps")
  endforeach()
endif()

if(KANNU_BUILD_TESTS)
  enable_testing()
  find_package(GTest 1.14 REQUIRED)
  include(GoogleTest)

  # No test may reach the desktop's keyring: with the session bus pointed nowhere, a call that
  # would fails instead.
  set(_no_keyring "DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/kannu-tests-use-no-keyring")

  add_executable(kannu_core_tests
    core/tests/audio_devices_tests.cpp
    core/tests/call_log_tests.cpp
    core/tests/chat_writing_tests.cpp
    core/tests/client_tests.cpp
    core/tests/configuration_tests.cpp
    core/tests/connection_watch_tests.cpp
    core/tests/guest_room_call_tests.cpp
    core/tests/guest_room_tests.cpp
    core/tests/guest_rooms_tests.cpp
    core/tests/json_tests.cpp
    core/tests/location_share_store_tests.cpp
    core/tests/location_shares_tests.cpp
    core/tests/location_signal_tests.cpp
    core/tests/map_people_tests.cpp
    core/tests/map_picture_store_tests.cpp
    core/tests/map_place_tests.cpp
    core/tests/mapping_tests.cpp
    core/tests/message_history_tests.cpp
    core/tests/message_text_tests.cpp
    core/tests/microphone_test_tests.cpp
    core/tests/relay_proof_tests.cpp
    core/tests/screen_place_tests.cpp
    core/tests/voice_room_tests.cpp)
  target_include_directories(kannu_core_tests PRIVATE core/src core/tests)
  target_link_libraries(kannu_core_tests PRIVATE kannu_core kannu_testing marmot_c
    GTest::gtest_main)
  gtest_discover_tests(kannu_core_tests PROPERTIES ENVIRONMENT "${_no_keyring}" TIMEOUT 120)

  # Real WebRTC between engines in one process: no sound device, loopback addresses only, and no
  # STUN server but in one test, whose server on 127.0.0.1 never answers.
  add_executable(kannu_call_tests core/tests/webrtc_call_engine_tests.cpp
    core/tests/silent_sound_server_tests.cpp)
  target_link_libraries(kannu_call_tests PRIVATE kannu_core kannu_testing GTest::gtest_main)
  gtest_discover_tests(kannu_call_tests PROPERTIES ENVIRONMENT "${_no_keyring}" TIMEOUT 120)
  add_test(NAME ChosenDevices COMMAND "${_webrtc_build}/chosen_devices_tests")
  add_test(NAME CallSound COMMAND "${_webrtc_build}/call_sound_tests")
  add_test(NAME OwnLoudness COMMAND "${_webrtc_build}/own_loudness_tests")
  add_test(NAME SoundProcessing COMMAND "${_webrtc_build}/sound_processing_tests")
  add_test(NAME Vp8Encoder COMMAND "${_webrtc_build}/vp8_encoder_tests")
  add_test(NAME Screen COMMAND "${_webrtc_build}/screen_tests")

  # One person in a call, without a window, for src/call-lab. No test of ctest's: it needs a relay
  # and another peer.
  add_executable(kannu-peer core/tests/call_peer.cpp)
  target_link_libraries(kannu-peer PRIVATE kannu_core)
  target_compile_options(kannu-peer PRIVATE -Wall -Wextra)

  # Runs only with KANNU_RELAY_TESTS=1; skipped otherwise.
  add_executable(kannu_relay_tests core/tests/location_relay_tests.cpp core/tests/relay_tests.cpp)
  target_include_directories(kannu_relay_tests PRIVATE core/tests)
  target_link_libraries(kannu_relay_tests PRIVATE kannu_core kannu_testing marmot_c
    GTest::gtest_main)
  gtest_discover_tests(kannu_relay_tests PROPERTIES ENVIRONMENT "${_no_keyring}" TIMEOUT 300)

  if(KANNU_BUILD_APP)
    # The view models against the fake service. No window, keyring or network.
    add_executable(kannu_models_tests
      models/tests/main.cpp
      models/tests/audio_devices_tests.cpp
      models/tests/call_choices_tests.cpp
      models/tests/session_tests.cpp
      models/tests/sign_out_tests.cpp
      models/tests/chat_tests.cpp
      models/tests/connection_tests.cpp
      models/tests/group_tests.cpp
      models/tests/voice_room_tests.cpp
      models/tests/screen_zoom_tests.cpp
      models/tests/portal_talk_key_tests.cpp
      models/tests/guest_rooms_tests.cpp
      models/tests/keyring_share_store_tests.cpp
      models/tests/location_map_tests.cpp
      models/tests/map_ground_tests.cpp
      models/tests/map_pictures_tests.cpp
      models/tests/relay_position_transport_tests.cpp)
    target_link_libraries(kannu_models_tests PRIVATE kannu_models kannu_testing GTest::gtest
      Qt6::Network Qt6::WebSockets)
    target_include_directories(kannu_models_tests PRIVATE core/tests)
    gtest_discover_tests(kannu_models_tests
      PROPERTIES ENVIRONMENT "${_no_keyring};QT_QPA_PLATFORM=offscreen" TIMEOUT 120)

    # What input does to the views, in windows of the offscreen platform.
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    add_executable(kannu_views_tests
      views/tests/main.cpp
      views/tests/audio_devices_button_tests.cpp
      views/tests/closing_tests.cpp
      views/tests/connection_line_tests.cpp
      views/tests/conversation_view_tests.cpp
      views/tests/leaving_button_tests.cpp
      views/tests/map_panel_tests.cpp
      views/tests/microphone_menu_tests.cpp
      views/tests/mute_and_deafen_tests.cpp
      views/tests/narrow_layout_tests.cpp
      views/tests/push_to_talk_tests.cpp
      views/tests/room_people_tests.cpp
      views/tests/share_settings_button_tests.cpp
      views/tests/shared_screen_tests.cpp
      views/tests/sign_out_view_tests.cpp
      views/tests/voice_room_bar_tests.cpp
      views/tests/volume_control_tests.cpp
      views/tests/watching_tests.cpp)
    target_link_libraries(kannu_views_tests PRIVATE kannu_models kannu_modelsplugin kannu_views
      kannu_viewsplugin kannu_testing GTest::gtest Qt6::Quick Qt6::QuickControls2 Qt6::Test
      Qt6::Widgets)
    target_include_directories(kannu_views_tests PRIVATE models/tests)
    gtest_discover_tests(kannu_views_tests TEST_FILTER "-*Button.*:MapPanel.*:VoiceRoomBar.*:VolumeControl.*:PushToTalk.*:MicrophoneMenu.*:MuteAndDeafen.*:RoomPeople.*:SignOutView.*:NarrowLayout.*:ConversationView.*:MessageLinksInView.*:ConnectionLine.*:Closing.*:Watching.*"
      PROPERTIES ENVIRONMENT "${_no_keyring};QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    set(_styles Fusion)
    if(EXISTS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}/org/kde/desktop/qmldir")
      list(APPEND _styles org.kde.desktop)
    endif()
    foreach(_style ${_styles})
      gtest_discover_tests(kannu_views_tests TEST_FILTER "*Button.*:MapPanel.*:VoiceRoomBar.*:VolumeControl.*:PushToTalk.*:MicrophoneMenu.*:MuteAndDeafen.*:RoomPeople.*:SignOutView.*:NarrowLayout.*:ConversationView.*:MessageLinksInView.*:ConnectionLine.*:Closing.*:Watching.*"
        TEST_PREFIX "${_style}/" TEST_LIST "kannu_views_tests_${_style}"
        PROPERTIES ENVIRONMENT
          "${_no_keyring};QT_QPA_PLATFORM=offscreen;QT_QUICK_CONTROLS_STYLE=${_style}"
          TIMEOUT 120)
    endforeach()

    # A guest room, and positions, through real relays. Skip themselves without
    # KANNU_RELAY_TESTS=1.
    add_executable(kannu_guest_relay_tests
      models/tests/main.cpp
      models/tests/guest_relay_tests.cpp
      models/tests/position_relay_tests.cpp)
    target_include_directories(kannu_guest_relay_tests PRIVATE core/tests)
    target_link_libraries(kannu_guest_relay_tests PRIVATE kannu_models kannu_testing GTest::gtest)
    target_compile_definitions(kannu_guest_relay_tests PRIVATE
      KANNU_GUEST_PAGE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../guest-page")
    gtest_discover_tests(kannu_guest_relay_tests
      PROPERTIES ENVIRONMENT "${_no_keyring};QT_QPA_PLATFORM=offscreen" TIMEOUT 300)

    # Draws each view over the fake service into a PNG, offscreen. Not a test: run by hand.
    qt_add_executable(kannu_view_shots models/tests/view_shots.cpp)
    target_link_libraries(kannu_view_shots PRIVATE kannu_models kannu_modelsplugin kannu_views
      kannu_viewsplugin kannu_testing Qt6::Widgets Qt6::Quick Qt6::QuickControls2)
  endif()
endif()
