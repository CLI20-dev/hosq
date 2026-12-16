option(HOSQ_TEST_ONLY_FAST_PATH "Require specialized execution for standard pipelines" OFF)
option(HOSQ_TEST_ONLY_SLOW_PATH "Exercise generic pipeline execution" OFF)
if(HOSQ_TEST_ONLY_FAST_PATH AND HOSQ_TEST_ONLY_SLOW_PATH)
  message(FATAL_ERROR "Select only one HOSQ test path")
elseif(HOSQ_TEST_ONLY_FAST_PATH)
  add_compile_definitions(HOSQ_TEST_ONLY_FAST_PATH)
elseif(HOSQ_TEST_ONLY_SLOW_PATH)
  add_compile_definitions(HOSQ_TEST_ONLY_SLOW_PATH)
endif()

find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  set(INSTALL_GTEST OFF)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    URL      https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Keep the standalone build opt-in. The combined tidy TU can hide missing includes.
add_library(hosq_check_headers OBJECT EXCLUDE_FROM_ALL)
set_target_properties(hosq_check_headers PROPERTIES UNITY_BUILD OFF)
target_link_libraries(hosq_check_headers PRIVATE hosq)
foreach(header IN LISTS HOSQ_PUBLIC_HEADERS)
  file(RELATIVE_PATH path "${PROJECT_SOURCE_DIR}/include" "${header}")
  if(NOT path MATCHES "^hosq/third_party/")
    set(source "${CMAKE_CURRENT_BINARY_DIR}/headers/${path}.cc")
    file(GENERATE OUTPUT "${source}" CONTENT "#include <${path}>\n")
    target_sources(hosq_check_headers PRIVATE "${source}")
  endif()
endforeach()

file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS "*.cc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}")

# Split compilation across CI runners. Local builds include every test by default.
# Keep each unity group together and route unmatched sources to core.
set(HOSQ_TEST_GROUP "all" CACHE STRING "Test group to build")
if(NOT HOSQ_TEST_GROUP STREQUAL "all")
  set(selected_sources)
  foreach(source IN LISTS TEST_SOURCES)
    file(RELATIVE_PATH path "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
    if(path MATCHES "^(json/test_(dom_|document|static_dom)|test_document_owner)")
      set(group json-dom)
    elseif(path MATCHES "^json/")
      set(group json)
    elseif(path MATCHES "^test_(binary|bson|cbor|flexbuffers|msgpack|toml|yaml|semantic_formats|writers)")
      set(group codecs)
    elseif(path MATCHES "^test_(document|format|generic_dom|reader_utf8|typed_document)")
      set(group documents)
    elseif(path MATCHES "^test_(key|type_|types|variant|optional|collect|mapping|entry_schema)")
      set(group schema)
    else()
      set(group core)
    endif()
    if(group STREQUAL HOSQ_TEST_GROUP)
      list(APPEND selected_sources "${source}")
    endif()
  endforeach()
  if(NOT selected_sources)
    message(FATAL_ERROR "Empty or unknown test group: ${HOSQ_TEST_GROUP}")
  endif()
  set(TEST_SOURCES ${selected_sources})
endif()

# Only group sources that instantiate the same readers. Keep header isolation
# checks and tests with conflicting local declarations in separate units.
set_source_files_properties(
  json/test_dom_dense.cc json/test_dom_key_scan.cc json/test_dom_mixed.cc
  json/test_dom_prefix.cc json/test_dom_reuse.cc
  PROPERTIES UNITY_GROUP dom_records)
set_source_files_properties(
  json/test_dom_compact.cc json/test_dom_duplication.cc json/test_dom_jit.cc
  PROPERTIES UNITY_GROUP dom_objects)
set_source_files_properties(
  json/test_document.cc json/test_static_dom.cc test_document_owner.cc
  PROPERTIES UNITY_GROUP dom_storage)
set_source_files_properties(
  test_generic_dom.cc test_format_document.cc test_reader_utf8.cc
  PROPERTIES UNITY_GROUP formats)

function(add_hosq_tests suffix cxx_std)
  set(target_name hosq_tests${suffix})
  add_executable(${target_name} ${TEST_SOURCES})
  target_compile_definitions(${target_name} PRIVATE HOSQ_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
  target_link_libraries(${target_name} PRIVATE hosq GTest::gtest GTest::gtest_main)
  string(REGEX REPLACE "cxx_std_" "" cxx_std_num ${cxx_std})
  set_target_properties(${target_name} PROPERTIES
    UNITY_BUILD_MODE GROUP
    CXX_STANDARD ${cxx_std_num}
    CXX_STANDARD_REQUIRED ON
  )
  target_compile_options(${target_name} PRIVATE
    $<IF:$<CXX_COMPILER_ID:MSVC>,/W4;/WX,-Wall;-Wextra;-Wpedantic;-Werror>
    $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>
  )
  string(REGEX REPLACE "^_" "" test_prefix ${suffix})
  gtest_discover_tests(${target_name}
    DISCOVERY_MODE PRE_TEST
    DISCOVERY_TIMEOUT 60
    TEST_PREFIX "${test_prefix}/"
  )
  add_test(NAME "${test_prefix}/match-boundaries"
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/support/check_match_boundaries.py
      --compiler ${CMAKE_CXX_COMPILER}
      --compiler-id ${CMAKE_CXX_COMPILER_ID}
      --standard c++${cxx_std_num}
      --source ${CMAKE_CURRENT_SOURCE_DIR}/support/match_compile.cpp
      --include ${PROJECT_SOURCE_DIR}/include
      --fast-float $<BOOL:${CXX_HOSQ_USE_FAST_FLOAT}>)
  # Syntax-only checks for public schemas with and without Variant.
  set_tests_properties("${test_prefix}/match-boundaries" PROPERTIES TIMEOUT 600)
endfunction()

add_hosq_tests("_cxx20" cxx_std_20)
if(NOT MSVC)
  add_hosq_tests("_cxx26" cxx_std_26)
endif()

set(HOSQ_TOML_CORPUS "$ENV{HOSQ_TOML_CORPUS}" CACHE PATH "Pinned toml-test source tree (optional)")
if(HOSQ_TOML_CORPUS)
  add_executable(hosq_toml_conformance support/toml_conformance.cpp)
  target_link_libraries(hosq_toml_conformance PRIVATE hosq)
  add_test(NAME corpus/toml-1.0 COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/support/check_toml_conformance.py
    $<TARGET_FILE:hosq_toml_conformance> ${HOSQ_TOML_CORPUS})
endif()

# Standalone so the allocation hook never affects the GoogleTest executable.
add_executable(hosq_zero_alloc_readers support/zero_alloc_readers.cpp)
target_link_libraries(hosq_zero_alloc_readers PRIVATE hosq)
add_test(NAME readers/zero-allocation COMMAND hosq_zero_alloc_readers)
