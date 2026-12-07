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

# G3RUH loopback through the real dw9600.c modulator/demodulator.
add_executable(test_g3ruh_loopback test_g3ruh_loopback.c
  ${SRC}/dw9600.c ${SRC}/hs_modes.c ${SRC}/modes_names.c)
target_include_directories(test_g3ruh_loopback PRIVATE ${SRC})
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_g3ruh_loopback PRIVATE -fcommon -w)
  target_link_libraries(test_g3ruh_loopback PRIVATE m)
elseif(MSVC)
  target_compile_definitions(test_g3ruh_loopback PRIVATE _CRT_SECURE_NO_WARNINGS WIN32)
endif()
add_test(NAME g3ruh_loopback COMMAND test_g3ruh_loopback)
