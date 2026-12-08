# QtTest's -functions lists the runnable slots from its compiled meta-object.
# A setup fixture protects full and CTest-filtered group invocations alike.
execute_process(
    COMMAND "${TEST_EXECUTABLE}" -functions
    RESULT_VARIABLE exit_code
    OUTPUT_VARIABLE listing
    ERROR_VARIABLE diagnostics
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(NOT exit_code STREQUAL "0")
    message(FATAL_ERROR "Could not enumerate Camera QtTest functions: ${exit_code}: ${diagnostics}")
endif()
string(REPLACE "\r\n" "\n" listing "${listing}")
string(REPLACE "\n" ";" listing "${listing}")
set(actual_functions)
foreach(line IN LISTS listing)
    if(NOT line MATCHES "^([A-Za-z_][A-Za-z0-9_]*)\\(\\)$")
        message(FATAL_ERROR "Unexpected Camera QtTest function listing: ${line}")
    endif()
    list(APPEND actual_functions "${CMAKE_MATCH_1}")
endforeach()
list(SORT actual_functions)
list(SORT EXPECTED_FUNCTIONS)
if(NOT actual_functions OR NOT actual_functions STREQUAL EXPECTED_FUNCTIONS)
    message(FATAL_ERROR
        "The Camera QtTest groups must cover every runnable slot exactly once.\n"
        "Declared by QtTest: ${actual_functions}\nAssigned: ${EXPECTED_FUNCTIONS}")
endif()
list(LENGTH actual_functions count)
message(STATUS "Camera QtTest inventory: ${count} functions assigned exactly once")
