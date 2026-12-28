# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(crt_tests crt_tests.cpp)
target_include_directories(crt_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(crt_tests PRIVATE crt_core)
add_test(NAME crt_tests COMMAND crt_tests)
