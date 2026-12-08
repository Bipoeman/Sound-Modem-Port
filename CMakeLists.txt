cmake_minimum_required(VERSION 3.16)
project(SoundModemPort VERSION 0.1.1 LANGUAGES C CXX)

# Unified port of UZ7HO SoundModem 1.14 + High-Speed SoundModem 0.27,
# based on G8BPQ's QtSoundModem (GPL-3.0-or-later).

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

option(SMP_BUILD_TESTS "Build modem loopback tests" ON)

# Sound card through Qt Multimedia instead of ALSA/OSS/PulseAudio. Always on
# for macOS (Core Audio); can be turned on for Linux to test that code path.
if(APPLE)
  set(SMP_QT_AUDIO_DEFAULT ON)
else()
  set(SMP_QT_AUDIO_DEFAULT OFF)
endif()
option(SMP_QT_AUDIO "Use the Qt Multimedia sound backend" ${SMP_QT_AUDIO_DEFAULT})

# Upstream audio code uses the Qt 5 QAudioDeviceInfo API, so Qt 5.15 is required.
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Network SerialPort Multimedia)

# FFTW3 single precision: pkg-config on Linux, CMake config (vcpkg) on Windows.
find_package(FFTW3f CONFIG QUIET)
if(NOT FFTW3f_FOUND)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(FFTW3F REQUIRED IMPORTED_TARGET fftw3f)
endif()

add_subdirectory(third_party/libfec)

set(SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Modem/DSP core shared by all platforms (no platform audio backend).
set(CORE_SOURCES
  ax25.c ax25_agw.c ax25_demod.c ax25_fec.c ax25_l2.c ax25_mod.c
  berlekamp.c galois.c rs.c RSUnit.c il2p.c dw9600.c
  kiss_mode.c rsid.c SMMain.c sm_main.c UZ7HOUtils.c
  ARDOPC.c ardopSampleArrays.c pktARDOP.c ofdm.c Modulate.c SoundInput.c
  BusyDetect.c
  modes_names.c hs_modes.c hs_sat.c resample.c
)

# Everything in the GUI app except main(), so the GUI test can link it too.
set(GUI_SOURCES
  QtSoundModem.cpp QtSoundModem.h Config.cpp smp_settings.cpp smp_settings.h ShowFilter.cpp
  tcpCode.cpp tcpCode.h 6pack.cpp
  QtSoundModem.ui ModemDialog.ui devicesDialog.ui filterWindow.ui calibrateDialog.ui
  QtSoundModem.qrc
)

if(WIN32)
  set(PLATFORM_SOURCES Waveout.c hid.c)
elseif(SMP_QT_AUDIO)
  set(PLATFORM_SOURCES qtaudio.cpp Linux.c)
else()
  set(PLATFORM_SOURCES ALSASound.c pulse.c audio.c Linux.c)
endif()

set(CORE_SRCS ${CORE_SOURCES})
list(TRANSFORM CORE_SRCS PREPEND ${SRC_DIR}/)

add_library(smp_core OBJECT ${CORE_SRCS})
set_target_properties(smp_core PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(smp_core PRIVATE ${SRC_DIR})
target_link_libraries(smp_core PRIVATE smp_fec)
if(TARGET FFTW3::fftw3f)
  target_link_libraries(smp_core PRIVATE FFTW3::fftw3f)
else()
  target_link_libraries(smp_core PRIVATE PkgConfig::FFTW3F)
endif()
if(WIN32)
  target_compile_definitions(smp_core PRIVATE
    WIN32 _WINDOWS UNICODE _UNICODE _ENABLE_EXTENDED_ALIGNED_STORAGE
    _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
endif()
# Legacy C code: silence noisy warnings rather than patching upstream style.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(smp_core PRIVATE
    -fcommon -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  # Clang 16+ makes these errors by default; the upstream C code relies on them.
  target_compile_options(smp_core PRIVATE -Wno-incompatible-function-pointer-types)
endif()
if(SMP_QT_AUDIO)
  target_compile_definitions(smp_core PRIVATE SMP_QT_AUDIO)
endif()

set(GUI_SRCS ${GUI_SOURCES} ${PLATFORM_SOURCES})
list(TRANSFORM GUI_SRCS PREPEND ${SRC_DIR}/)

add_library(smp_gui OBJECT ${GUI_SRCS})
# PUBLIC autogen dir: main.cpp and the GUI test include the generated ui_*.h.
target_include_directories(smp_gui PUBLIC ${SRC_DIR} ${CMAKE_CURRENT_BINARY_DIR}/smp_gui_autogen/include)
target_link_libraries(smp_gui PUBLIC
  Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::SerialPort Qt5::Multimedia
  smp_fec)

if(TARGET FFTW3::fftw3f)
  target_link_libraries(smp_gui PUBLIC FFTW3::fftw3f)
else()
  target_link_libraries(smp_gui PUBLIC PkgConfig::FFTW3F)
endif()

if(WIN32)
  target_compile_definitions(smp_gui PUBLIC
    WIN32 _WINDOWS UNICODE _UNICODE _ENABLE_EXTENDED_ALIGNED_STORAGE
    _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
  target_link_libraries(smp_gui PUBLIC winmm setupapi ws2_32 shell32)
elseif(SMP_QT_AUDIO)
  target_compile_definitions(smp_gui PUBLIC SMP_QT_AUDIO)
  target_link_libraries(smp_gui PUBLIC ${CMAKE_DL_LIBS} m pthread)
else()
  find_package(ALSA REQUIRED)
  target_link_libraries(smp_gui PUBLIC ALSA::ALSA ${CMAKE_DL_LIBS} m pthread)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(smp_gui PUBLIC
    $<$<COMPILE_LANGUAGE:C>:-fcommon -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types>)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_compile_options(smp_gui PUBLIC $<$<COMPILE_LANGUAGE:C>:-Wno-incompatible-function-pointer-types>)
endif()

set(APP_SOURCES ${SRC_DIR}/main.cpp)
if(WIN32)
  list(APPEND APP_SOURCES ${SRC_DIR}/QtSoundModem.rc)
endif()

add_executable(soundmodem WIN32 MACOSX_BUNDLE $<TARGET_OBJECTS:smp_core> $<TARGET_OBJECTS:smp_gui> ${APP_SOURCES})
target_link_libraries(soundmodem PRIVATE smp_gui)

if(APPLE)
  # SoundModem.app; the Info.plist asks for microphone access, without
  # which macOS silently records nothing.
  set_target_properties(soundmodem PROPERTIES
    OUTPUT_NAME SoundModem
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.bipoeman.soundmodemport
    MACOSX_BUNDLE_BUNDLE_NAME SoundModem
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})
endif()

install(TARGETS soundmodem RUNTIME DESTINATION bin BUNDLE DESTINATION .)

if(SMP_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
