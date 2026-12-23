cmake_minimum_required(VERSION 3.16)
project(tcpbench LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Data race detection. Use a separate build directory; it slows everything down.
option(TCPBENCH_TSAN "Build with ThreadSanitizer" OFF)
if(TCPBENCH_TSAN)
  add_compile_options(-fsanitize=thread)
  add_link_options(-fsanitize=thread)
endif()

find_package(Threads REQUIRED)

add_library(tcpbench_core
  src/io.cpp
  src/read_buffer.cpp
  src/protocol.cpp
  src/echo_session.cpp
  src/server_common.cpp
  src/thread_pool.cpp
  src/connection.cpp
  src/event_loop.cpp
  src/stats.cpp)
target_include_directories(tcpbench_core PUBLIC include)
target_compile_options(tcpbench_core PUBLIC -Wall -Wextra -Wpedantic)
target_link_libraries(tcpbench_core PUBLIC Threads::Threads)

foreach(name blocking_server thread_per_client_server thread_pool_server
             epoll_server load_generator)
  add_executable(${name} src/${name}.cpp)
  target_link_libraries(${name} PRIVATE tcpbench_core)
endforeach()

enable_testing()
foreach(name test_protocol test_io test_echo_session test_thread_pool
             test_connection test_stats)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE tcpbench_core)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 30)
endforeach()
