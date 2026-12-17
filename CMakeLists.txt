cmake_minimum_required(VERSION 3.20)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" HOSQ_VERSION_RAW)
string(STRIP "${HOSQ_VERSION_RAW}" HOSQ_VERSION)

project(hosq VERSION ${HOSQ_VERSION} LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CXX_HOSQ_ENABLE_TEST "Enable building tests" OFF)

option(CXX_HOSQ_ENABLE_CLANG_TIDY "Run the required clang-tidy checks in the default build" OFF)

option(CXX_HOSQ_ENABLE_SANITIZERS "Enable address and undefined behavior sanitizers" OFF)
if(CXX_HOSQ_ENABLE_SANITIZERS)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

file(GLOB_RECURSE HOSQ_PUBLIC_HEADERS CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hh"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)

add_library(hosq INTERFACE)
add_library(hosq::hosq ALIAS hosq)

target_sources(hosq
    INTERFACE
        FILE_SET HEADERS
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/include
        FILES ${HOSQ_PUBLIC_HEADERS}
)

target_include_directories(hosq
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(hosq INTERFACE cxx_std_20)

option(CXX_HOSQ_ENABLE_JSON_DOM_JIT "Specialize recurring JSON DOM records at runtime on AArch64 and x86-64" OFF)
if(CXX_HOSQ_ENABLE_JSON_DOM_JIT)
  target_compile_definitions(hosq INTERFACE HOSQ_ENABLE_JSON_DOM_JIT=1)
endif()

option(CXX_HOSQ_USE_FAST_FLOAT "Use bundled fast_float for number decoding" ON)
if(CXX_HOSQ_USE_FAST_FLOAT)
  target_compile_definitions(hosq INTERFACE HOSQ_USE_FAST_FLOAT=1)
else()
  target_compile_definitions(hosq INTERFACE HOSQ_USE_FAST_FLOAT=0)
endif()

set(HOSQ_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/hosq")
set(HOSQ_TARGETS_EXPORT_NAME hosqTargets)

install(
  TARGETS hosq
  EXPORT ${HOSQ_TARGETS_EXPORT_NAME}
  FILE_SET HEADERS DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE
  DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}
)

install(
  FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/include/hosq/third_party/fast_float/LICENSE-APACHE
    ${CMAKE_CURRENT_SOURCE_DIR}/include/hosq/third_party/fast_float/LICENSE-BOOST
    ${CMAKE_CURRENT_SOURCE_DIR}/include/hosq/third_party/fast_float/LICENSE-MIT
    ${CMAKE_CURRENT_SOURCE_DIR}/include/hosq/third_party/fast_float/README.md
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/hosq/third_party/fast_float
)

install(
  EXPORT ${HOSQ_TARGETS_EXPORT_NAME}
  FILE ${HOSQ_TARGETS_EXPORT_NAME}.cmake
  NAMESPACE hosq::
  DESTINATION ${HOSQ_INSTALL_CMAKEDIR}
)

configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/hosqConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/hosqConfig.cmake
  INSTALL_DESTINATION ${HOSQ_INSTALL_CMAKEDIR}
  NO_SET_AND_CHECK_MACRO
)

write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/hosqConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)

install(
  FILES
    ${CMAKE_CURRENT_BINARY_DIR}/hosqConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/hosqConfigVersion.cmake
  DESTINATION ${HOSQ_INSTALL_CMAKEDIR}
)

if(CXX_HOSQ_ENABLE_TEST)
  enable_testing()
  add_subdirectory(tests)
endif()

if(CXX_HOSQ_ENABLE_TEST OR CXX_HOSQ_ENABLE_CLANG_TIDY)
  # Include headers even when no test has instantiated their backend yet.
  set(tidy_includes "")
  foreach(header IN LISTS HOSQ_PUBLIC_HEADERS)
    file(RELATIVE_PATH path "${PROJECT_SOURCE_DIR}/include" "${header}")
    if(NOT path MATCHES "^hosq/third_party/")
      string(APPEND tidy_includes "#include <${path}>\n")
    endif()
  endforeach()
  set(tidy_source "${PROJECT_BINARY_DIR}/hosq_tidy_headers.cc")
  file(GENERATE OUTPUT "${tidy_source}" CONTENT "${tidy_includes}")
  add_library(hosq_tidy_headers OBJECT EXCLUDE_FROM_ALL "${tidy_source}")
  target_link_libraries(hosq_tidy_headers PRIVATE hosq)

  if(CXX_HOSQ_ENABLE_CLANG_TIDY)
    set(tidy_default ALL)
  endif()
  set(tidy_command run-clang-tidy -p "${PROJECT_BINARY_DIR}"
    "-config-file=${PROJECT_SOURCE_DIR}/.clang-tidy")
  set(tidy_headers "/hosq_tidy_headers[.]cc$")
  set(tidy_tests "${PROJECT_SOURCE_DIR}/tests/")
  add_custom_target(clang-tidy ${tidy_default}
    COMMAND ${tidy_command} "${tidy_headers}" "${tidy_tests}"
    VERBATIM USES_TERMINAL)

  # Split the same compilation database by analysis time. New tests outside
  # the document group automatically run in the complementary core job.
  set(tidy_documents "json/|test_(document|dom|generic_dom|format|reader|typed_document)")
  add_custom_target(clang-tidy-documents
    COMMAND ${tidy_command} "${tidy_headers}" "${tidy_tests}(?:${tidy_documents})"
    VERBATIM USES_TERMINAL)
  add_custom_target(clang-tidy-core
    COMMAND ${tidy_command} "${tidy_tests}(?!${tidy_documents})"
    VERBATIM USES_TERMINAL)
endif()
