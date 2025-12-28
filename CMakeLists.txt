cmake_minimum_required(VERSION 3.20)

project(orderbook_lab LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4 /permissive- /EHsc)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(orderbook_lib
  src/analytics.cpp
  src/csv.cpp
  src/engine.cpp
  src/order_book.cpp
  src/types.cpp
)

target_include_directories(orderbook_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(ob src/main.cpp)
target_link_libraries(ob PRIVATE orderbook_lib)

enable_testing()
add_executable(ob_tests tests/ob_tests.cpp)
target_link_libraries(ob_tests PRIVATE orderbook_lib)
add_test(NAME ob_tests COMMAND ob_tests)

