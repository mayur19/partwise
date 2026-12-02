cmake_minimum_required(VERSION 3.20)
project(partwise LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)

add_library(partwise STATIC
  src/common.cpp
  src/catalog.cpp
  src/fixture.cpp
  src/gen.cpp
  src/reference.cpp
  src/engine.cpp
  src/harness.cpp
  src/json.cpp
)
target_include_directories(partwise PUBLIC include)
target_link_libraries(partwise PUBLIC Threads::Threads)

foreach(tool pw_gen pw_conform pw_fixtures pw_concurrent pw_bench pw_serve)
  string(REPLACE "_" "-" exe ${tool})
  add_executable(${exe} tools/${tool}.cpp)
  target_link_libraries(${exe} PRIVATE partwise)
endforeach()

enable_testing()
add_executable(pw-tests tests/test_main.cpp tests/test_core.cpp tests/test_reference.cpp tests/test_harness.cpp)
target_link_libraries(pw-tests PRIVATE partwise)
target_compile_definitions(pw-tests PRIVATE PW_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME unit COMMAND pw-tests)
add_test(NAME fixtures COMMAND pw-fixtures ${CMAKE_SOURCE_DIR}/tests/fixtures)
