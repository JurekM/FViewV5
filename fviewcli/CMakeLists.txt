# fviewcli -- FView's formatters on the command line.

add_executable(fviewcli main.cpp Output.cpp Output.h ${FVIEW_WINDOWS_MANIFEST})
if(WIN32)
  target_sources(fviewcli PRIVATE fviewcli.rc)
  target_include_directories(fviewcli PRIVATE ${FVIEW_GENERATED_DIR})
endif()

target_link_libraries(fviewcli PRIVATE fview_backend)

find_package(spdlog CONFIG REQUIRED)
target_link_libraries(fviewcli PRIVATE spdlog::spdlog)

# End-to-end: the real executable, its exact exit codes and the bytes on stdout.
if(BUILD_TESTS)
  set(RUN ${CMAKE_CURRENT_SOURCE_DIR}/tests/RunFviewcli.cmake)
  # Inputs written here, not checked-out files: git may give a checkout CRLF line endings
  # (it does on GitHub's Windows runners), and fviewcli writes every line with '\n', so a
  # byte-for-byte test against a checked-out file passed or failed by how it was cloned.
  set(INPUT ${CMAKE_CURRENT_BINARY_DIR}/e2e-lf.txt)
  set(INPUT_CRLF ${CMAKE_CURRENT_BINARY_DIR}/e2e-crlf.txt)
  # NEWLINE_STYLE, not file(WRITE): on Windows file(WRITE) turns every '\n' into "\r\n".
  # No tabs: the text formatter expands them to spaces, as the viewer shows them.
  set(E2E_LINES "first line\n    indented by spaces\nUTF-8: zażółć gęślą jaźń\n\nlast line\n")
  file(CONFIGURE OUTPUT ${INPUT} CONTENT "${E2E_LINES}" @ONLY NEWLINE_STYLE UNIX)
  file(CONFIGURE OUTPUT ${INPUT_CRLF} CONTENT "${E2E_LINES}" @ONLY NEWLINE_STYLE WIN32)
  function(fviewcli_test name code args)
    add_test(NAME fviewcli_${name}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:fviewcli> "-DARGS=${args}"
                     -DEXPECTED_CODE=${code} ${ARGN} -P ${RUN})
  endfunction()
  fviewcli_test(help          0 "--help")
  fviewcli_test(whole_file    0 "${INPUT}" -DEXPECTED_FILE=${INPUT})
  # CRLF in, LF out: each line is written as its text and '\n', by design.
  fviewcli_test(crlf_to_lf    0 "${INPUT_CRLF}" -DEXPECTED_FILE=${INPUT})
  fviewcli_test(nothing_found 1 "--find;zzqqxxnevermatches;${INPUT}")
  fviewcli_test(no_input      2 "")
  fviewcli_test(missing_file  2 "no-such-file.txt")
  fviewcli_test(bad_option    2 "--bogus;${INPUT}")
endif()
