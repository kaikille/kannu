# libkannu_webrtc.so: the call engine on LiveKit's build of WebRTC, compiled with clang against
# the libc++ that build carries and linked with every symbol of libwebrtc.a hidden, so it exports
# the C functions of include/kannu_webrtc.h alone. The top-level build makes it as a project of
# its own, since the rest of the app is built with the system's compiler and C++ library.
cmake_minimum_required(VERSION 3.28)
project(kannu_webrtc LANGUAGES CXX)

set(KANNU_WEBRTC_DIR "" CACHE PATH "The unpacked webrtc-linux-x64-release archive")
if(NOT EXISTS "${KANNU_WEBRTC_DIR}/lib/libwebrtc.a")
  message(FATAL_ERROR "No libwebrtc.a under KANNU_WEBRTC_DIR: ${KANNU_WEBRTC_DIR}")
endif()
find_package(Threads REQUIRED)
find_package(X11 REQUIRED)
# WebRTC's screen capture speaks to the desktop portal over GDBus and imports PipeWire's pictures
# through GBM and DRM. It loads libpipewire itself, through the stubs in libwebrtc.a.
find_package(PkgConfig REQUIRED)
pkg_check_modules(KANNU_CAPTURE REQUIRED IMPORTED_TARGET gio-2.0 gbm libdrm)
# Headers alone: pulse_devices.cc loads libpulse when it is first needed, as WebRTC does.
pkg_check_modules(KANNU_PULSE REQUIRED libpulse)

set(_include "${KANNU_WEBRTC_DIR}/include")
set(_engine src/call_engine.cc src/portal_screen_source.cc src/screen.cc src/silent_audio_device.cc)
add_library(kannu_webrtc SHARED ${_engine} src/pulse_devices.cc)
target_link_options(kannu_webrtc PRIVATE -Wl,--exclude-libs,ALL -Wl,-z,defs
  "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
set_target_properties(kannu_webrtc PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
set(_targets kannu_webrtc)

option(KANNU_BUILD_TESTS "Build the tests of what never leaves the library" ON)
if(KANNU_BUILD_TESTS)
  # Without pulse_devices.cc, whose place the test takes.
  add_executable(chosen_devices_tests tests/chosen_devices_tests.cc ${_engine})
  add_executable(call_sound_tests tests/call_sound_tests.cc)
  add_executable(own_loudness_tests tests/own_loudness_tests.cc)
  add_executable(sound_processing_tests tests/sound_processing_tests.cc)
  add_executable(vp8_encoder_tests tests/vp8_encoder_tests.cc)
  add_executable(screen_tests tests/screen_tests.cc src/screen.cc)
  list(APPEND _targets chosen_devices_tests call_sound_tests own_loudness_tests
    sound_processing_tests vp8_encoder_tests screen_tests)
endif()

foreach(_target ${_targets})
  target_include_directories(${_target} PRIVATE include src ${KANNU_PULSE_INCLUDE_DIRS})
  target_include_directories(${_target} SYSTEM BEFORE PRIVATE
    "${_include}/third_party/libc++/src/include" "${_include}/third_party/libc++abi/src/include"
    "${_include}/buildtools/third_party/libc++" "${_include}" "${_include}/out-x64-release/gen"
    "${_include}/third_party/abseil-cpp" "${_include}/third_party/libyuv/include")
  # As WebRTC's own ninja files compile against these headers.
  target_compile_options(${_target} PRIVATE -std=c++20 -fno-exceptions -nostdinc++
    -fvisibility=hidden -fvisibility-inlines-hidden -Wall -Wno-unused-parameter)
  # The three WEBRTC_USE_ defines change the layout of DesktopCaptureOptions, so they are WebRTC's
  # own, from desktop_capture.ninja.
  target_compile_definitions(${_target} PRIVATE WEBRTC_POSIX WEBRTC_LINUX NDEBUG
    WEBRTC_USE_X11 WEBRTC_USE_PIPEWIRE WEBRTC_USE_GIO
    _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE _LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS
    _LIBCXXABI_DISABLE_VISIBILITY_ANNOTATIONS _LIBCPP_INSTRUMENTED_WITH_ASAN=0
    ABSL_ALLOCATOR_NOTHROW=1)
  target_link_options(${_target} PRIVATE -nostdlib++ -Wl,--gc-sections)
  target_link_libraries(${_target} PRIVATE "${KANNU_WEBRTC_DIR}/lib/libwebrtc.a" X11::X11
    PkgConfig::KANNU_CAPTURE Threads::Threads ${CMAKE_DL_LIBS} m)
endforeach()
