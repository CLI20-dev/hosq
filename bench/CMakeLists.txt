cmake_minimum_required(VERSION 3.22)
project(hosq_format_benchmarks LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(HOSQ_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

find_package(benchmark REQUIRED)
find_package(PkgConfig REQUIRED)

find_package(tomlplusplus REQUIRED)
find_package(ryml REQUIRED)
find_package(msgpack-cxx REQUIRED)
pkg_check_modules(LIBCBOR REQUIRED IMPORTED_TARGET libcbor)
find_package(nlohmann_json REQUIRED)
pkg_check_modules(LIBBSON REQUIRED IMPORTED_TARGET libbson-1.0)
find_package(Flatbuffers REQUIRED)

set(HOSQ_BENCH_GLAZE_INCLUDE "" CACHE PATH "Glaze 9.1.0 include directory")
if(NOT EXISTS "${HOSQ_BENCH_GLAZE_INCLUDE}/glaze/glaze.hpp")
  message(FATAL_ERROR "Set HOSQ_BENCH_GLAZE_INCLUDE to the Glaze include directory")
endif()

# The case list and C++ registry both come from cases/, one header per input.
file(GLOB case_headers CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/support/cases" "support/cases/*.hh")
set(registry "")
set(entries "")
foreach(header IN LISTS case_headers)
  get_filename_component(name "${header}" NAME_WE)
  string(REPLACE "-" "_" factory "${name}")
  string(APPEND registry "#include \"cases/${header}\"\n")
  string(APPEND entries "  CaseSpec{\"${name}\", &${factory}},\n")
endforeach()
file(CONFIGURE OUTPUT case_registry.hh CONTENT
"#pragma once
#include <array>
#include <string_view>
@registry@
namespace hosq_bench {
struct CaseSpec { std::string_view name; PlainDoc (*make)(); };
inline constexpr std::array case_specs{
@entries@};
}
" @ONLY)

add_executable(generate_inputs EXCLUDE_FROM_ALL support/generate_inputs.cc)
target_include_directories(generate_inputs PRIVATE "${HOSQ_ROOT}/include" "${CMAKE_CURRENT_SOURCE_DIR}/support" "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(generate_workloads EXCLUDE_FROM_ALL support/workloads/generate.cc)
target_include_directories(generate_workloads PRIVATE "${HOSQ_ROOT}/include" "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_link_libraries(generate_workloads PRIVATE nlohmann_json::nlohmann_json ryml::ryml)

set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/support/inputs.sha256")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
file(STRINGS "${manifest}" inputs)

set(HOSQ_BENCH_READ_DIR "" CACHE PATH "Use an existing fixture directory instead of generating inputs")
# Older build trees cached the source directory as the default.
if(NOT HOSQ_BENCH_READ_DIR OR HOSQ_BENCH_READ_DIR STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/read")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(HOSQ_BENCH_READ_DIR "${CMAKE_CURRENT_BINARY_DIR}/read")
  set(fixtures "")
  foreach(entry IN LISTS inputs)
    string(REGEX REPLACE "^[0-9a-f]+  " "" path "${entry}")
    list(APPEND fixtures "${HOSQ_BENCH_READ_DIR}/${path}")
  endforeach()
  set(stamp "${CMAKE_CURRENT_BINARY_DIR}/inputs.verified")
  add_custom_command(OUTPUT "${stamp}" ${fixtures}
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${stamp}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/support/workloads/fixtures.py"
      "${HOSQ_BENCH_READ_DIR}" $<TARGET_FILE:generate_inputs> $<TARGET_FILE:generate_workloads>
    COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
    DEPENDS generate_inputs generate_workloads support/workloads/fixtures.py support/inputs.sha256
      support/read/json/geonames/input.json support/read/json/natural-earth/input.json
    COMMENT "Generating and verifying benchmark inputs"
    VERBATIM)
  add_custom_target(bench_inputs DEPENDS "${stamp}" ${fixtures})
endif()

function(add_hosq_format_bench format)
  set(target "hosq_bench_${format}")
  add_library(${target}_dependencies INTERFACE)
  if(TARGET bench_inputs)
    add_dependencies(${target}_dependencies bench_inputs)
  endif()
  target_include_directories(${target}_dependencies INTERFACE "${HOSQ_ROOT}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/support" "${CMAKE_CURRENT_BINARY_DIR}")
  target_include_directories(${target}_dependencies SYSTEM INTERFACE "${HOSQ_BENCH_GLAZE_INCLUDE}")
  target_compile_options(${target}_dependencies INTERFACE -O3 -DNDEBUG)
  target_compile_definitions(${target}_dependencies INTERFACE HOSQ_BENCH_READ_DIR="${HOSQ_BENCH_READ_DIR}")
  target_link_libraries(${target}_dependencies INTERFACE benchmark::benchmark nlohmann_json::nlohmann_json ${ARGN})

  set(mains "")
  set(declarations "")
  set(entries "")
  foreach(input IN LISTS inputs)
    if(NOT input MATCHES "^[0-9a-f]+  ${format}/([^/]+)/")
      continue()
    endif()
    set(name "${CMAKE_MATCH_1}")
    set(main "${format}/${name}/main.cc")
    list(APPEND mains "${main}")
    string(REPLACE "-" "_" id "${name}")
    set(ns "${format}_cases::${id}")
    string(APPEND declarations "namespace ${ns} { void register_case(Seed); }\n")
    string(APPEND entries "  ${ns}::register_case,\n")
    add_executable(${format}_${id} EXCLUDE_FROM_ALL "${main}")
    target_compile_definitions(${format}_${id} PRIVATE
      HOSQ_CASE_INPUT="${CMAKE_CURRENT_SOURCE_DIR}/${format}/${name}/${name}.${format}")
    target_link_libraries(${format}_${id} PRIVATE ${target}_dependencies)
  endforeach()
  file(CONFIGURE OUTPUT "${format}_suite.cc" CONTENT
"#include \"suite.hh\"
namespace hosq_bench {
@declarations@
}
int main(int argc, char** argv) {
  using namespace hosq_bench;
  return run_suite(argc, argv, {
@entries@});
}
" @ONLY)
  add_executable(${target} "${CMAKE_CURRENT_BINARY_DIR}/${format}_suite.cc" ${mains})
  set_target_properties(${target} PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 4)
  target_compile_definitions(${target} PRIVATE HOSQ_BENCH_COMBINED)
  target_link_libraries(${target} PRIVATE ${target}_dependencies)
endfunction()

set(YYJSON_SOURCE "" CACHE FILEPATH "Path to yyjson 0.12.0 src/yyjson.c")
if(NOT EXISTS "${YYJSON_SOURCE}")
  message(FATAL_ERROR "Set YYJSON_SOURCE to the yyjson 0.12.0 src/yyjson.c file")
endif()
get_filename_component(YYJSON_INCLUDE "${YYJSON_SOURCE}" DIRECTORY)
add_library(yyjson_reference STATIC "${YYJSON_SOURCE}")
target_compile_options(yyjson_reference PRIVATE -O3 -DNDEBUG)
target_include_directories(yyjson_reference PUBLIC "${YYJSON_INCLUDE}")
add_hosq_format_bench(json nlohmann_json::nlohmann_json yyjson_reference)
add_executable(json_write_layout EXCLUDE_FROM_ALL json/diagnostics/json_write_layout.cc)
target_link_libraries(json_write_layout PRIVATE hosq_bench_json_dependencies)
add_hosq_format_bench(toml tomlplusplus::tomlplusplus)
add_hosq_format_bench(yaml ryml::ryml)
add_hosq_format_bench(msgpack msgpack-cxx)
add_hosq_format_bench(cbor PkgConfig::LIBCBOR)
add_hosq_format_bench(bson PkgConfig::LIBBSON)
add_hosq_format_bench(flexbuffers flatbuffers::flatbuffers)

foreach(tool IN ITEMS number_parse number_array)
  add_executable(${tool} EXCLUDE_FROM_ALL json/diagnostics/${tool}.cc)
  target_include_directories(${tool} PRIVATE "${HOSQ_ROOT}/include")
endforeach()
