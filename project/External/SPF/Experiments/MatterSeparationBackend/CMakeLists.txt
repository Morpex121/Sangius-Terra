cmake_minimum_required(VERSION 3.20)
project(spf_matter_backend_probe LANGUAGES CXX)

# OPTIONAL isolated backend probe target. NOT included by default SPF Core build.
# Requires external pinned Manifold v4.0.0 (Apache-2.0) built separately; see PROVENANCE.md.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT DEFINED MANIFOLD_SOURCE_DIR OR NOT DEFINED MANIFOLD_LIBRARY)
  message(FATAL_ERROR "This optional probe requires -DMANIFOLD_SOURCE_DIR=<pinned manifold source> and -DMANIFOLD_LIBRARY=<built manifold.lib>; default SPF build does not build it.")
endif()

add_executable(spf-manifold-probe manifold_probe.cpp)
target_include_directories(spf-manifold-probe PRIVATE "${MANIFOLD_SOURCE_DIR}/include")
target_link_libraries(spf-manifold-probe PRIVATE "${MANIFOLD_LIBRARY}")
if(MSVC)
  target_compile_options(spf-manifold-probe PRIVATE /W4 /permissive- /utf-8 /fp:precise)
  target_link_libraries(spf-manifold-probe PRIVATE psapi)
endif()
