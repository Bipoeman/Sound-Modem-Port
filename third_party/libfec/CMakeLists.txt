# Portable subset of libfec (Phil Karn, KA9Q), LGPL-2.1 - see COPYING.LGPL.
# Replaces the fec.dll shipped with UZ7HO High-Speed SoundModem.
add_library(smp_fec STATIC
  viterbi27_port.c
  init_rs_char.c
  encode_rs_char.c
  decode_rs_char.c
  smp_fec.c
)
target_include_directories(smp_fec PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(smp_fec PROPERTIES
  C_STANDARD 99
  POSITION_INDEPENDENT_CODE ON
  AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
  target_compile_definitions(smp_fec PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
