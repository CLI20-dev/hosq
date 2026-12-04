cmake_minimum_required(VERSION 3.22)
project(hosq_format_benchmarks LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(HOSQ_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

find_package(benchmark REQUIRED)
find_package(PkgConfig REQUIRED)

find_package(tomlplusplus REQUIRED)
find_package(ryml REQUIRED)
find_package(yaml-cpp REQUIRED)
find_package(msgpack-cxx REQUIRED)
pkg_check_modules(LIBCBOR REQUIRED IMPORTED_TARGET libcbor)
find_package(nlohmann_json REQUIRED)
pkg_check_modules(LIBBSON REQUIRED IMPORTED_TARGET libbson-1.0)
find_package(Flatbuffers REQUIRED)

set(HOSQ_BENCH_GLAZE_INCLUDE "" CACHE PATH "Glaze 9.1.0 include directory")

function(add_hosq_format_bench format case fixture)
  set(target "hosq_bench_${format}")
  set(case_dir "${CMAKE_CURRENT_SOURCE_DIR}/${format}/${case}")
  string(REPLACE "-" "_" case_id "${case}")
  set(fixture_file "${case_dir}/${fixture}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fixture_file}")
  file(READ "${fixture_file}" fixture_hex HEX)
  string(REGEX REPLACE "(..)" [=[@byte@\1]=] fixture_bytes "${fixture_hex}")
  string(ASCII 92 backslash)
  string(REPLACE "@byte@" "${backslash}x" fixture_bytes "${fixture_bytes}")
  file(CONFIGURE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${format}_${case_id}_fixture.hh"
    CONTENT "#pragma once
inline constexpr char kFixture[] = \"@fixture_bytes@\";
"
    @ONLY)

  add_executable(${target} "${case_dir}/main.cc")
  target_include_directories(${target} PRIVATE
    "${HOSQ_ROOT}/include" "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_options(${target} PRIVATE -O3 -DNDEBUG)
  target_link_libraries(${target} PRIVATE benchmark::benchmark ${ARGN})
  if(HOSQ_BENCH_GLAZE_INCLUDE)
    set_property(TARGET ${target} PROPERTY CXX_STANDARD 23)
    target_include_directories(${target} SYSTEM PRIVATE "${HOSQ_BENCH_GLAZE_INCLUDE}")
    target_compile_definitions(${target} PRIVATE HOSQ_BENCH_WITH_GLAZE=1)
  endif()
endfunction()

add_hosq_format_bench(json typed-record-array input.json)
add_hosq_format_bench(toml typed-record-array input.toml tomlplusplus::tomlplusplus)
add_hosq_format_bench(yaml typed-record-array input.yaml ryml::ryml yaml-cpp::yaml-cpp)
add_hosq_format_bench(msgpack typed-record-array input.msgpack msgpack-cxx)
add_hosq_format_bench(cbor typed-record-array input.cbor PkgConfig::LIBCBOR nlohmann_json::nlohmann_json)
add_hosq_format_bench(bson typed-record-array input.bson PkgConfig::LIBBSON)
add_hosq_format_bench(flexbuffers typed-record-array input.flexbuffers flatbuffers::flatbuffers)
