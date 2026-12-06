execute_process(
    COMMAND "${SIMULATOR}"
    INPUT_FILE "${SCENARIO}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE actual
    ERROR_VARIABLE error
)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Simulator exited with ${result}\n${error}")
endif()

file(READ "${EXPECTED}" expected)
string(REPLACE "\r\n" "\n" actual "${actual}")
string(REPLACE "\r\n" "\n" expected "${expected}")
if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "Demo output differs\nExpected:\n${expected}\nActual:\n${actual}")
endif()
