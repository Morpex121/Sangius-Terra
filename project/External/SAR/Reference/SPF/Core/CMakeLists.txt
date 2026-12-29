cmake_minimum_required(VERSION 3.20)
project(SangiusPhysicsCore VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(spf_core STATIC
  src/ThermalMaterial.cpp
  src/MaterialCsv.cpp
  src/RepresentationMapping.cpp
)
target_include_directories(spf_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(MSVC)
  target_compile_options(spf_core PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(spf_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(spf-core cli/main.cpp)
target_link_libraries(spf-core PRIVATE spf_core)

enable_testing()
add_executable(spf_core_tests tests/test_thermal.cpp)
target_link_libraries(spf_core_tests PRIVATE spf_core)
add_test(NAME spf_core_tests COMMAND spf_core_tests)
set_tests_properties(spf_core_tests PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

add_executable(spf_representation_tests tests/test_representation.cpp)
target_link_libraries(spf_representation_tests PRIVATE spf_core)
add_test(NAME spf_representation_tests COMMAND spf_representation_tests)
set_tests_properties(spf_representation_tests PROPERTIES
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.."
)
