cmake_minimum_required(VERSION 3.20)
project(SangiusAdaptiveRuntimeCore VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(sar_core STATIC
  src/LegacyGovernor.cpp
  src/Actuators.cpp
  src/WorkScheduler.cpp
  src/Profiles.cpp
  src/AdaptiveController.cpp
  src/TraceRunner.cpp
  src/SpfContract.cpp
  src/SpfContractV2.cpp
)
target_include_directories(sar_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(MSVC)
  target_compile_options(sar_core PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(sar_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(sar-core cli/main.cpp src/Scenarios.cpp src/SpfScenario.cpp)
target_link_libraries(sar-core PRIVATE sar_core)
if(WIN32)
  target_link_libraries(sar-core PRIVATE psapi)
endif()

enable_testing()
add_executable(sar_tests tests/test_sar.cpp src/Scenarios.cpp src/SpfScenario.cpp)
target_link_libraries(sar_tests PRIVATE sar_core)
if(WIN32)
  target_link_libraries(sar_tests PRIVATE psapi)
endif()
add_test(NAME sar_core_tests COMMAND sar_tests)
set_tests_properties(sar_core_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")
