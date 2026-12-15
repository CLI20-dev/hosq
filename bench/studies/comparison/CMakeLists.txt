cmake_minimum_required(VERSION 3.20)
project(hosq_comparison LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(benchmark CONFIG REQUIRED)

set(YYJSON_SOURCE "" CACHE FILEPATH "Path to yyjson.c")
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

add_comparison_case(dom dom)
option(HOSQ_BENCH_DOM_ONLY "Build only the HOSQ/yyjson DOM comparison" OFF)
if(HOSQ_BENCH_DOM_ONLY)
  return()
endif()

add_comparison_case(writer writer)
add_comparison_case(typed_owned typed_owned)
add_comparison_case(record_order record_order)
target_compile_definitions(hosq_bench_record_order PRIVATE HOSQ_ENABLE_JSON_DOM_JIT=1)

set(GLAZE_SOURCE_DIR "" CACHE PATH "Path to Glaze 8.3.0")
if(NOT EXISTS "${GLAZE_SOURCE_DIR}/include/glaze/glaze.hpp")
  message(FATAL_ERROR "Set GLAZE_SOURCE_DIR to Glaze 8.3.0")
endif()

add_library(comparison_glaze INTERFACE)
target_include_directories(comparison_glaze SYSTEM INTERFACE "${GLAZE_SOURCE_DIR}/include")

foreach(name IN ITEMS id_only partial_fields all_fields all_fields_randomize
                      id_only_pretty partial_fields_pretty all_fields_pretty
                      all_fields_randomize_pretty)
  add_comparison_case("${name}" "${name}" comparison_glaze)
endforeach()

add_comparison_case(partial_fields_randomize partial_fields comparison_glaze)
target_compile_definitions(hosq_bench_partial_fields_randomize PRIVATE HOSQ_BENCH_SHUFFLED_INPUT)
