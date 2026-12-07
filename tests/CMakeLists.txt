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
