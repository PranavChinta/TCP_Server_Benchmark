cmake_minimum_required(VERSION 3.16)
project(tcpbench LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_library(tcpbench_core
  src/io.cpp
  src/protocol.cpp
  src/echo_session.cpp)
target_include_directories(tcpbench_core PUBLIC include)
target_compile_options(tcpbench_core PUBLIC -Wall -Wextra -Wpedantic)

add_executable(blocking_server src/blocking_server.cpp)
target_link_libraries(blocking_server PRIVATE tcpbench_core)

enable_testing()
find_package(Threads REQUIRED)
foreach(name test_protocol test_io test_echo_session)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE tcpbench_core Threads::Threads)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 10)
endforeach()
