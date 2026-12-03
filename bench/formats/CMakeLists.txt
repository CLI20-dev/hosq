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

function(add_hosq_format_bench target source)
  add_executable(${target} ${source})
  target_include_directories(${target} PRIVATE "${HOSQ_ROOT}/include" "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_options(${target} PRIVATE -O3 -DNDEBUG)
  target_link_libraries(${target} PRIVATE benchmark::benchmark ${ARGN})
endfunction()

add_hosq_format_bench(hosq_bench_toml bench_toml.cc tomlplusplus::tomlplusplus)
add_hosq_format_bench(hosq_bench_yaml bench_yaml.cc ryml::ryml yaml-cpp::yaml-cpp)
add_hosq_format_bench(hosq_bench_msgpack bench_msgpack.cc msgpack-cxx)
add_hosq_format_bench(hosq_bench_cbor bench_cbor.cc PkgConfig::LIBCBOR nlohmann_json::nlohmann_json)
add_hosq_format_bench(hosq_bench_bson bench_bson.cc PkgConfig::LIBBSON)
add_hosq_format_bench(hosq_bench_flexbuffers bench_flexbuffers.cc flatbuffers::flatbuffers)
