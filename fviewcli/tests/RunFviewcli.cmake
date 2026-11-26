# Runs fviewcli and checks its exit code -- and, when EXPECTED_FILE is given, that what it
# wrote to stdout is that file, byte for byte. ctest's WILL_FAIL cannot tell exit code 1
# ("nothing found") from 2 ("error"), and the design gives them different meanings.
#   cmake -DEXE=... -DARGS="a;b" -DEXPECTED_CODE=n [-DEXPECTED_FILE=...] -P RunFviewcli.cmake
execute_process(COMMAND ${EXE} ${ARGS} RESULT_VARIABLE code OUTPUT_FILE ${CMAKE_CURRENT_BINARY_DIR}/fviewcli-out.txt)
if(NOT code EQUAL EXPECTED_CODE)
  message(FATAL_ERROR "fviewcli ${ARGS}: exit code ${code}, expected ${EXPECTED_CODE}")
endif()
if(EXPECTED_FILE)
  file(READ ${CMAKE_CURRENT_BINARY_DIR}/fviewcli-out.txt actual HEX)
  file(READ ${EXPECTED_FILE} expected HEX)
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "fviewcli ${ARGS}: stdout is not ${EXPECTED_FILE} byte for byte")
  endif()
endif()
