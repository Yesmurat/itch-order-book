cmake_minimum_required(VERSION 3.16)

project(itch_order_book CXX)

# Default to an optimized build. Tests use CHECK(), which stays active under NDEBUG.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_compile_options(-Wall -Wextra)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ------------------------------------------------------------------------------------
# The decoder lives in src/, the book in book/.

add_executable(itch_model_cli src/itch_model_cli.cpp)
target_include_directories(itch_model_cli PRIVATE ${CMAKE_SOURCE_DIR}/src)

add_executable(order_book_cli book/order_book_cli.cpp)
target_include_directories(order_book_cli PRIVATE ${CMAKE_SOURCE_DIR}/src)

add_executable(order_book_latency book/order_book_latency.cpp)
target_include_directories(order_book_latency PRIVATE ${CMAKE_SOURCE_DIR}/src)

# ------------------------------------------------------------------------------------
# Tests live in tests/, so they need src/ and book/ explicitly.

enable_testing()

add_executable(test_itch_decoder tests/test_itch_decoder.cpp)
target_include_directories(test_itch_decoder PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME itch_decoder COMMAND test_itch_decoder)

add_executable(test_order_table tests/test_order_table.cpp)
target_include_directories(test_order_table PRIVATE ${CMAKE_SOURCE_DIR}/book)
add_test(NAME order_table COMMAND test_order_table)
# Fail rather than hang if probes degrade (the tombstone regression took minutes).
set_tests_properties(order_table PROPERTIES TIMEOUT 30)

add_executable(test_price_book tests/test_price_book.cpp)
target_include_directories(test_price_book PRIVATE ${CMAKE_SOURCE_DIR}/book)
add_test(NAME price_book COMMAND test_price_book)

add_executable(test_order_book tests/test_order_book.cpp)
target_include_directories(test_order_book PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/book)
add_test(NAME order_book COMMAND test_order_book)
