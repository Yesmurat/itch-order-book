# Build configuration for the ITCH decoder, order book, CLIs, and tests.

# Declare the minimum CMake version for the project.
cmake_minimum_required(VERSION 3.16)

# Declare the project name and that it uses C++ language (CXX).
project(itch_order_book CXX)

# Default to an optimized build. Tests use CHECK(), which stays active under NDEBUG.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Enable warnings.
add_compile_options(-Wall -Wextra)

# Set the target C++ standard to C++17.
set(CMAKE_CXX_STANDARD 17)

# Make C++17 mandatory.
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ------------------------------------------------------------------------------------
# The decoder lives in src/, the book in book/.

# Create "itch_model_cli" target and add path to its include files.
add_executable(itch_model_cli src/itch_model_cli.cpp)
target_include_directories(itch_model_cli PRIVATE ${CMAKE_SOURCE_DIR}/src)

# Create "order_book_cli" target and add path to its include files.
add_executable(order_book_cli book/order_book_cli.cpp)
target_include_directories(order_book_cli PRIVATE ${CMAKE_SOURCE_DIR}/src)

# Create "order_book_latency" target and add path to its include files.
add_executable(order_book_latency book/order_book_latency.cpp)
target_include_directories(order_book_latency PRIVATE ${CMAKE_SOURCE_DIR}/src)

# ------------------------------------------------------------------------------------
# Tests live in tests/, so they need src/ and book/ explicitly.

# Turn on CTest support for the project.
enable_testing()

# Create a test_itch_decoder target, add path to its include files, and treat it as a test.
add_executable(test_itch_decoder tests/test_itch_decoder.cpp)
target_include_directories(test_itch_decoder PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME itch_decoder COMMAND test_itch_decoder)

# Create a test_order_table target, add path to its include files, and treat it as a test.
add_executable(test_order_table tests/test_order_table.cpp)
target_include_directories(test_order_table PRIVATE ${CMAKE_SOURCE_DIR}/book)
add_test(NAME order_table COMMAND test_order_table)
# Fail rather than hang if probes degrade (the tombstone regression took minutes).
set_tests_properties(order_table PROPERTIES TIMEOUT 30)

# Create a test_price_book target, add path to its include files, and treat it as a test.
add_executable(test_price_book tests/test_price_book.cpp)
target_include_directories(test_price_book PRIVATE ${CMAKE_SOURCE_DIR}/book)
add_test(NAME price_book COMMAND test_price_book)

# Create a test_order_book target, add paths to its include files, and treat it as a test.
add_executable(test_order_book tests/test_order_book.cpp)
target_include_directories(test_order_book PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/book)
add_test(NAME order_book COMMAND test_order_book)
