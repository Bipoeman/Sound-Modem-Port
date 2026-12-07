# Synthetic satellite frames at every rate: satencode -> satdecode.
# Each framing/rate was also confirmed to decode identically in the original
# (Mobitex: output format and the dropping of frames with a bad block too).
set(CASES aausat4:2400:34:- aausat4:9600:30:- u482c:4800:32:afgmsk u482c:2400:33:afgmsk
          ax100:19200:29:- ax100:9600:36:- ax100:4800:35:-
          lilacsat2:4800:31:- lilacsat2:4800:31:gap
          mobitex:4800:28:1 mobitex:4800:28:4 mobitex:4800:28:12 mobitex:4800:28:3.1)
set(fail 0)
foreach(c IN LISTS CASES)
  string(REPLACE ":" ";" parts "${c}")
  list(GET parts 0 fr)
  list(GET parts 1 baud)
  list(GET parts 2 speed)
  list(GET parts 3 opt)
  if(opt STREQUAL "-")
    set(opt "")
  endif()
  string(REPLACE "." ":" opt "${opt}")  # "3.1" -> "3:1" (block 1 bad: no output)
  string(MAKE_C_IDENTIFIER "sat_${fr}_${baud}_${opt}" wavname)
  set(wav "${WORKDIR}/${wavname}.wav")
  execute_process(COMMAND ${SATENCODE} ${fr} ${baud} ${wav} ${opt} OUTPUT_VARIABLE expect OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE r1)
  execute_process(COMMAND ${SATDECODE} ${wav} ${speed} OUTPUT_VARIABLE got OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE r2)
  if(r1 EQUAL 0 AND r2 EQUAL 0 AND got STREQUAL expect)
    message(STATUS "ok:   ${fr} ${baud} ${opt}")
  else()
    message(STATUS "FAIL: ${fr} ${baud} ${opt}")
    math(EXPR fail "${fail}+1")
  endif()
endforeach()
if(fail GREATER 0)
  message(FATAL_ERROR "${fail} satellite loopback case(s) failed")
endif()
