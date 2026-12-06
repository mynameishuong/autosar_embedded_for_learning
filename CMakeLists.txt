cmake_minimum_required(VERSION 3.20)
project(autosar_cabin_fan VERSION 1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(autosar_ecu STATIC
    src/cabin_fan.c
    src/can_if.c
    src/com.c
    src/dcm.c
    src/dem.c
    src/ecum.c
    src/pdu_r.c
    src/rte.c
)
target_include_directories(autosar_ecu PUBLIC include)

add_executable(autosar_sim sim/main.c)
target_link_libraries(autosar_sim PRIVATE autosar_ecu)
if(MSVC)
    target_compile_definitions(autosar_sim PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(WIN32)
    add_library(autosar_host STATIC
        src/host/board.c
        src/host/boot_model.c
        src/host/bus.c
        src/host/cdd_tach.c
        src/host/crypto_cng.c
        src/host/crypto_service.c
        src/host/host_osek.c
        src/host/mem.c
        src/host/nv_record.c
        src/host/radio.c
        src/host/secure.c
    )
    target_include_directories(autosar_host PUBLIC include)
    target_link_libraries(autosar_host PUBLIC bcrypt)
    add_executable(driver_demo sim/driver_demo.c)
    target_link_libraries(driver_demo PRIVATE autosar_ecu autosar_host)
    add_executable(boot_demo sim/boot_demo.c)
    target_link_libraries(boot_demo PRIVATE autosar_ecu autosar_host)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(test_ecu tests/test_ecu.c)
    target_link_libraries(test_ecu PRIVATE autosar_ecu)
    add_test(NAME ecu COMMAND test_ecu)

    if(WIN32)
        add_executable(test_drivers tests/test_drivers.c)
        target_link_libraries(test_drivers PRIVATE autosar_host)
        add_test(NAME host_drivers COMMAND test_drivers)
        add_test(NAME driver_loop COMMAND driver_demo)
        add_test(NAME boot_trial COMMAND boot_demo trial)
        add_test(NAME boot_rollback COMMAND boot_demo rollback)
        add_test(NAME boot_recovery COMMAND boot_demo recovery)
    endif()

    add_test(NAME demo COMMAND ${CMAKE_COMMAND}
        "-DSIMULATOR=$<TARGET_FILE:autosar_sim>"
        "-DSCENARIO=${CMAKE_CURRENT_SOURCE_DIR}/scenarios/demo.trace"
        "-DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/scenarios/demo.expected"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_demo.cmake"
    )

    find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME arxml COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_arxml.py"
        )
    endif()
endif()
