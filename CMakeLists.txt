cmake_minimum_required(VERSION 3.16...4.1)

# std::filesystem in the app needs macOS 10.15.
if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
endif()

project(mondrian VERSION 0.2.0
        DESCRIPTION "Neural digital voice for HF radio"
        LANGUAGES C)

# Built on its own, everything is on. Pulled into another project with
# add_subdirectory(), only the library is, and the parent's settings are left alone.
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(MONDRIAN_TOP_LEVEL ON)
else()
  set(MONDRIAN_TOP_LEVEL OFF)
endif()
option(MONDRIAN_BUILD_TOOLS "Build the command-line tool and the test programs" ${MONDRIAN_TOP_LEVEL})
option(MONDRIAN_BUILD_APP   "Build the desktop application (downloads GLFW, Dear ImGui, miniaudio)" ${MONDRIAN_TOP_LEVEL})
option(MONDRIAN_SHARED      "Also build the library as a shared library (.so, .dylib, .dll), for other languages" OFF)

set(MONDRIAN_WEIGHTS "${CMAKE_CURRENT_SOURCE_DIR}/weights/mondrian.bin")

if(MONDRIAN_TOP_LEVEL)
  if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
  endif()
  # Every program lands in one folder, so the tools and the app sit beside the weights.
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
  set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
endif()

# The library must be optimised in every build type, debug included: without it
# the networks run several times slower than real time. MSVC refuses /O2 together
# with the run-time checks of its debug configuration, so those go for C.
if(MSVC AND MONDRIAN_TOP_LEVEL)
  string(REGEX REPLACE "/RTC[1csu]*" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
endif()

function(mondrian_fast target)
  if(MSVC)
    if(MONDRIAN_TOP_LEVEL)
      target_compile_options(${target} PRIVATE /O2 /fp:fast /W3)
    else()   # the parent's debug flags keep /RTC1, which /O2 may not join
      target_compile_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/O2> /fp:fast /W3)
    endif()
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE -O3 -ffast-math -Wall -Wextra)
  endif()
endfunction()

# ---------------------------------------------------------------- the library
add_library(mondrian STATIC c/mondrian.c c/mondrian.h c/rx.inc)
add_library(mondrian::mondrian ALIAS mondrian)
target_include_directories(mondrian PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/c>
  $<INSTALL_INTERFACE:include>)
set_target_properties(mondrian PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
mondrian_fast(mondrian)
find_library(MATH_LIBRARY m)
if(MATH_LIBRARY)
  target_link_libraries(mondrian PUBLIC ${MATH_LIBRARY})
endif()

# The same library, shared, for programs in other languages (Python ctypes,
# C#, Rust ...). Every mondrian_* function is exported, also from a DLL.
if(MONDRIAN_SHARED)
  add_library(mondrian_shared SHARED c/mondrian.c c/mondrian.h c/rx.inc)
  add_library(mondrian::shared ALIAS mondrian_shared)
  target_include_directories(mondrian_shared PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/c>
    $<INSTALL_INTERFACE:include>)
  set_target_properties(mondrian_shared PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    OUTPUT_NAME mondrian
    ARCHIVE_OUTPUT_NAME mondrian_dll          # the DLL's import library, apart from the static mondrian.lib
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MINOR})
  mondrian_fast(mondrian_shared)
  if(MATH_LIBRARY)
    target_link_libraries(mondrian_shared PRIVATE ${MATH_LIBRARY})
  endif()
endif()

# The HF channel simulator: not part of the codec, used by tests and the app.
add_library(mondrian_chansim STATIC c/chansim.c c/chansim.h)
add_library(mondrian::chansim ALIAS mondrian_chansim)
target_include_directories(mondrian_chansim PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/c>)
set_target_properties(mondrian_chansim PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
mondrian_fast(mondrian_chansim)
if(MATH_LIBRARY)
  target_link_libraries(mondrian_chansim PUBLIC ${MATH_LIBRARY})
endif()

# ------------------------------------------------------- command line and tests
if(MONDRIAN_BUILD_TOOLS)
  function(mondrian_tool name)
    add_executable(${name} ${ARGN})
    set_target_properties(${name} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    mondrian_fast(${name})
    target_link_libraries(${name} PRIVATE mondrian)
  endfunction()

  mondrian_tool(mondrian_cli c/mondrian_cli.c)
  set_target_properties(mondrian_cli PROPERTIES OUTPUT_NAME mondrian)
  mondrian_tool(test_mondrian c/test_mondrian.c)
  mondrian_tool(latency_test c/latency_test.c)
  mondrian_tool(lock_test c/lock_test.c)
  mondrian_tool(rekey_test c/rekey_test.c)
  mondrian_tool(mondrian_example_loopback examples/loopback.c)
  target_link_libraries(lock_test PRIVATE mondrian_chansim)
  target_link_libraries(rekey_test PRIVATE mondrian_chansim)

  include(CTest)
  if(BUILD_TESTING)
    # The C library against reference vectors from the Python original.
    add_test(NAME reference_vectors
             COMMAND test_mondrian "${MONDRIAN_WEIGHTS}" "${CMAKE_CURRENT_SOURCE_DIR}/c/testdata")
    set_tests_properties(reference_vectors PROPERTIES PASS_REGULAR_EXPRESSION "PASS" FAIL_REGULAR_EXPRESSION "FAIL")
    # The library example, streaming in 20 ms blocks.
    add_test(NAME example_loopback
             COMMAND mondrian_example_loopback "${MONDRIAN_WEIGHTS}" "${CMAKE_CURRENT_SOURCE_DIR}/c/testdata/speech.f32"
                     "${CMAKE_CURRENT_BINARY_DIR}/loopback_out.f32")
    # WAV in, over the air (no channel), WAV out: the receiver must lock and read the callsign.
    add_test(NAME wav_round_trip
             COMMAND ${CMAKE_COMMAND}
               -DCLI=$<TARGET_FILE:mondrian_cli>
               -DWEIGHTS=${MONDRIAN_WEIGHTS}
               -DSPEECH=${CMAKE_CURRENT_SOURCE_DIR}/example/speech.wav
               -DWORK=${CMAKE_CURRENT_BINARY_DIR}/round_trip
               -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/round_trip.cmake)
  endif()
endif()

# ---------------------------------------------------------------- desktop app
if(MONDRIAN_BUILD_APP)
  add_subdirectory(app)
endif()

# -------------------------------------------------------------------- install
include(GNUInstallDirs)
install(TARGETS mondrian ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(MONDRIAN_SHARED)
  install(TARGETS mondrian_shared
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(FILES c/mondrian.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(MONDRIAN_BUILD_TOOLS)
  install(TARGETS mondrian_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
# The weights: beside the programs on Windows, in share/ on Linux, inside the
# app bundle on macOS (see app/), or in share/ when there is no app.
if(WIN32)
  install(FILES "${MONDRIAN_WEIGHTS}" DESTINATION ${CMAKE_INSTALL_BINDIR})
elseif(NOT APPLE OR NOT MONDRIAN_BUILD_APP)
  install(FILES "${MONDRIAN_WEIGHTS}" DESTINATION ${CMAKE_INSTALL_DATADIR}/mondrian)
endif()
install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})

if(MONDRIAN_TOP_LEVEL)
  set(CPACK_PACKAGE_NAME "mondrian")
  set(CPACK_PACKAGE_VENDOR "Mondrian")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
  set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
  if(WIN32 OR APPLE)
    set(CPACK_GENERATOR ZIP)
  else()
    set(CPACK_GENERATOR TGZ)
  endif()
  include(CPack)
endif()
