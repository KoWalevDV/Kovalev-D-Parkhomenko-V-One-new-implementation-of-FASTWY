cmake_minimum_required(VERSION 3.20)
project(FastWY LANGUAGES CXX)

set(PATRICIASD_SOURCE_DIR "" CACHE PATH "Path to PATRICIAMINE/patricia-sd-cpp")
if(NOT EXISTS "${PATRICIASD_SOURCE_DIR}/include/patriciasd/patricia_trie.hpp")
    message(FATAL_ERROR "Set PATRICIASD_SOURCE_DIR to the PatriciaSD C++ sources.")
endif()

add_library(fastwy_core
    src/fastwy.cpp src/patricia_miner.cpp
    "${PATRICIASD_SOURCE_DIR}/src/dataset.cpp"
    "${PATRICIASD_SOURCE_DIR}/src/item_order.cpp"
    "${PATRICIASD_SOURCE_DIR}/src/patricia_trie.cpp")
target_compile_features(fastwy_core PUBLIC cxx_std_20)
target_include_directories(fastwy_core PRIVATE "${PATRICIASD_SOURCE_DIR}/include")
target_include_directories(fastwy_core SYSTEM PRIVATE "${PATRICIASD_SOURCE_DIR}/third_party")
add_executable(fastwy src/main.cpp)
target_link_libraries(fastwy PRIVATE fastwy_core)

enable_testing()
add_test(NAME toy_exact COMMAND ${CMAKE_COMMAND}
    -DPROGRAM=$<TARGET_FILE:fastwy> -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/toy.cmake)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME exhaustive_oracle COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/exhaustive_oracle.py $<TARGET_FILE:fastwy>)
    add_test(NAME patricia_oracle COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/exhaustive_oracle.py $<TARGET_FILE:fastwy> --patricia)
    add_test(NAME patricia_map_oracle COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/exhaustive_oracle.py $<TARGET_FILE:fastwy> --patricia-map)
    add_test(NAME hash_oracle COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/exhaustive_oracle.py $<TARGET_FILE:fastwy> --hash)
endif()

add_executable(fastwy_core_tests tests/core_tests.cpp)
target_link_libraries(fastwy_core_tests PRIVATE fastwy_core)
target_include_directories(fastwy_core_tests PRIVATE "${PATRICIASD_SOURCE_DIR}/include")
add_test(NAME core_modules COMMAND fastwy_core_tests)
