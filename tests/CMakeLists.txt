set(SRC ${PROJECT_SOURCE_DIR}/src)

add_executable(test_fec test_fec.c)
target_link_libraries(test_fec PRIVATE smp_fec)
add_test(NAME fec COMMAND test_fec)

add_executable(test_resample test_resample.c ${SRC}/resample.c)
target_include_directories(test_resample PRIVATE ${SRC})
if(NOT MSVC)
  target_link_libraries(test_resample PRIVATE m)
endif()
add_test(NAME resample COMMAND test_resample)

add_executable(test_hs_modes test_hs_modes.c ${SRC}/hs_modes.c ${SRC}/modes_names.c)
target_include_directories(test_hs_modes PRIVATE ${SRC})
add_test(NAME hs_modes COMMAND test_hs_modes)

add_executable(test_settings_import test_settings_import.cpp
  ${SRC}/smp_settings.cpp ${SRC}/hs_modes.c ${SRC}/modes_names.c)
target_include_directories(test_settings_import PRIVATE ${SRC})
target_link_libraries(test_settings_import PRIVATE Qt5::Core)
if(MSVC)
  target_compile_definitions(test_settings_import PRIVATE _CRT_SECURE_NO_WARNINGS WIN32)
endif()
add_test(NAME settings_import COMMAND test_settings_import)

# Full-duplex RX-during-TX and DCD/CSMA bypass against the real modem core.
set(FD_EXTRA_SRCS)
if(WIN32)
  list(APPEND FD_EXTRA_SRCS ${SRC}/hid.c)
endif()
add_executable(test_fullduplex test_fullduplex.c $<TARGET_OBJECTS:smp_core> ${FD_EXTRA_SRCS})
target_include_directories(test_fullduplex PRIVATE ${SRC})
target_link_libraries(test_fullduplex PRIVATE smp_fec)
if(TARGET FFTW3::fftw3f)
  target_link_libraries(test_fullduplex PRIVATE FFTW3::fftw3f)
else()
  target_link_libraries(test_fullduplex PRIVATE PkgConfig::FFTW3F)
endif()
if(WIN32)
  target_compile_definitions(test_fullduplex PRIVATE _CRT_SECURE_NO_WARNINGS WIN32 UNICODE _UNICODE)
  target_link_libraries(test_fullduplex PRIVATE winmm ws2_32 setupapi)
else()
  target_link_libraries(test_fullduplex PRIVATE m pthread)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_fullduplex PRIVATE -fcommon -w)
endif()
add_test(NAME fullduplex COMMAND test_fullduplex)

# Standard 12 kHz modes (AFSK/BPSK/QPSK), mixed 48 kHz (AFSK + G3RUH), and AGWPE protocol.
add_executable(test_std_and_agw test_std_and_agw.c $<TARGET_OBJECTS:smp_core> ${FD_EXTRA_SRCS})
target_include_directories(test_std_and_agw PRIVATE ${SRC})
target_link_libraries(test_std_and_agw PRIVATE smp_fec)
if(TARGET FFTW3::fftw3f)
  target_link_libraries(test_std_and_agw PRIVATE FFTW3::fftw3f)
else()
  target_link_libraries(test_std_and_agw PRIVATE PkgConfig::FFTW3F)
endif()
if(WIN32)
  target_compile_definitions(test_std_and_agw PRIVATE _CRT_SECURE_NO_WARNINGS WIN32 UNICODE _UNICODE)
  target_link_libraries(test_std_and_agw PRIVATE winmm ws2_32 setupapi)
else()
  target_link_libraries(test_std_and_agw PRIVATE m pthread)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_std_and_agw PRIVATE -fcommon -w)
endif()
add_test(NAME std_and_agw COMMAND test_std_and_agw)

# Programs that run the real modem core (dw9600.c + HS framers) with
# stand-ins for the rest of the application (dw_stubs.c).
function(smp_modem_program name source)
  add_executable(${name} ${source} dw_stubs.c
    ${SRC}/dw9600.c ${SRC}/hs_modes.c ${SRC}/hs_sat.c ${SRC}/modes_names.c)
  target_include_directories(${name} PRIVATE ${SRC} ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${name} PRIVATE smp_fec)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -fcommon -w)
    target_link_libraries(${name} PRIVATE m)
  elseif(MSVC)
    target_compile_definitions(${name} PRIVATE _CRT_SECURE_NO_WARNINGS WIN32)
  endif()
endfunction()

# Loopback with noise for G3RUH, Manchester and HAPN.
smp_modem_program(test_g3ruh_loopback test_g3ruh_loopback.c)
add_test(NAME modem_loopback COMMAND test_g3ruh_loopback)

# Transmissions recorded from the original UZ7HO HS SoundModem 0.27.
smp_modem_program(test_interop_vectors test_interop_vectors.c)
add_test(NAME interop_vectors COMMAND test_interop_vectors ${CMAKE_CURRENT_SOURCE_DIR}/vectors)

# Satellite deframers: public recordings vs the original's output ...
smp_modem_program(test_sat_vectors test_sat_vectors.c)
add_test(NAME sat_vectors COMMAND test_sat_vectors ${CMAKE_CURRENT_SOURCE_DIR}/vectors/sat)

# ... and synthetic frames at every rate.
smp_modem_program(satdecode tools/satdecode.c)
add_executable(satencode tools/satencode.c)
target_link_libraries(satencode PRIVATE smp_fec)
if(NOT MSVC)
  target_link_libraries(satencode PRIVATE m)
endif()
add_test(NAME sat_loopback COMMAND ${CMAKE_COMMAND}
  -DSATENCODE=$<TARGET_FILE:satencode> -DSATDECODE=$<TARGET_FILE:satdecode>
  -DWORKDIR=${CMAKE_CURRENT_BINARY_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/sat_loopback.cmake)

# Developer tools (not tests): decode/encode WAVs for one HS mode.
smp_modem_program(wavdecode tools/wavdecode.c)
smp_modem_program(wavencode tools/wavencode.c)

# Drives the real GUI (offscreen) through menus and dialogs. Linux only for
# now: Windows CI would need the offscreen platform plugin deployed.
if(NOT WIN32)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Test)
  add_executable(test_gui gui/test_gui.cpp gui/app_main.cpp
    $<TARGET_OBJECTS:smp_core> $<TARGET_OBJECTS:smp_gui>)
  set_target_properties(test_gui PROPERTIES AUTOMOC ON)
  target_link_libraries(test_gui PRIVATE smp_gui Qt5::Test)
  add_test(NAME gui COMMAND test_gui)
  set_tests_properties(gui PROPERTIES TIMEOUT 300 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
