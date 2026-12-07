cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(DarkReignPortMasterDataTests LANGUAGES CXX)
    enable_testing()
    add_subdirectory(../../data data)
endif()

add_executable(darkreign_portmaster_data_tests gog_data_tests.cpp)
target_link_libraries(darkreign_portmaster_data_tests PRIVATE darkreign_portmaster_data)
add_test(NAME portmaster-gog-data-bounds COMMAND darkreign_portmaster_data_tests)

set(DARKREIGN_TEST_GOG_EXE "" CACHE FILEPATH "Private English GOG dkreign.exe")
set(DARKREIGN_TEST_PACKED_EXE "" CACHE FILEPATH "Private pinned Future of War dkreign.exe")
if(DARKREIGN_TEST_GOG_EXE AND DARKREIGN_TEST_PACKED_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME portmaster-gog-data-parity
             COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_parity.py"
                     "$<TARGET_FILE:darkreign_portmaster_data_tests>"
                     "${DARKREIGN_TEST_GOG_EXE}" "${DARKREIGN_TEST_PACKED_EXE}")
endif()
