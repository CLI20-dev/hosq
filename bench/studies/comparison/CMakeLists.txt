cmake_minimum_required(VERSION 3.20)
project(hosq_comparison LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(benchmark CONFIG REQUIRED)

set(YYJSON_SOURCE "$ENV{YYJSON_SOURCE}" CACHE FILEPATH "Path to yyjson.c")
if(NOT EXISTS "${YYJSON_SOURCE}")
  message(FATAL_ERROR "Set YYJSON_SOURCE to yyjson.c")
endif()
get_filename_component(YYJSON_INCLUDE "${YYJSON_SOURCE}" DIRECTORY)
add_library(comparison_yyjson STATIC "${YYJSON_SOURCE}")
target_include_directories(comparison_yyjson PUBLIC "${YYJSON_INCLUDE}")

option(CXX_HOSQ_USE_FAST_FLOAT "Use bundled fast_float" ON)

function(add_comparison_case name source)
  add_executable("hosq_bench_${name}" "${source}.cc")
  target_include_directories("hosq_bench_${name}" PRIVATE ../../../include)
  target_link_libraries("hosq_bench_${name}"
    PRIVATE comparison_yyjson benchmark::benchmark ${ARGN})
  target_compile_definitions("hosq_bench_${name}" PRIVATE
    HOSQ_USE_FAST_FLOAT=$<BOOL:${CXX_HOSQ_USE_FAST_FLOAT}>)
endfunction()

add_comparison_case(dom ../../dom/main)

add_comparison_case(writer writer)
add_comparison_case(typed_views typed_views)
set(GLAZE_SOURCE_DIR "$ENV{GLAZE_SOURCE_DIR}" CACHE PATH "Path to Glaze 9.1.0")
if(NOT EXISTS "${GLAZE_SOURCE_DIR}/include/glaze/glaze.hpp")
  message(FATAL_ERROR "Set GLAZE_SOURCE_DIR to Glaze 9.1.0")
endif()

add_library(comparison_glaze INTERFACE)
target_include_directories(comparison_glaze SYSTEM INTERFACE "${GLAZE_SOURCE_DIR}/include")

function(add_projection name source)
  add_comparison_case("${name}" "${source}" comparison_glaze)
  foreach(option IN LISTS ARGN)
    target_compile_definitions("hosq_bench_${name}" PRIVATE HOSQ_BENCH_${option}_INPUT)
  endforeach()
endfunction()

foreach(projection IN ITEMS id_only partial_fields all_fields)
  add_projection("${projection}" "${projection}")
  add_projection("${projection}_pretty" "${projection}" PRETTY)
endforeach()
add_projection(partial_fields_shuffled partial_fields SHUFFLED)
add_projection(all_fields_shuffled all_fields SHUFFLED)
add_projection(all_fields_shuffled_pretty all_fields SHUFFLED PRETTY)
