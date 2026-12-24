cmake_minimum_required(VERSION 3.20...4.1)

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
add_library(mondrian STATIC src/mondrian.c include/mondrian.h src/rx.inc)
add_library(mondrian::mondrian ALIAS mondrian)
target_include_directories(mondrian PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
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
  add_library(mondrian_shared SHARED src/mondrian.c include/mondrian.h src/rx.inc)
  add_library(mondrian::shared ALIAS mondrian_shared)
  target_include_directories(mondrian_shared PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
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
add_library(mondrian_chansim STATIC src/chansim.c include/chansim.h)
add_library(mondrian::chansim ALIAS mondrian_chansim)
target_include_directories(mondrian_chansim PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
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

  mondrian_tool(mondrian_cli src/mondrian_cli.c)
  set_target_properties(mondrian_cli PROPERTIES OUTPUT_NAME mondrian)
  mondrian_tool(test_mondrian tests/test_mondrian.c)
  mondrian_tool(latency_test tests/latency_test.c)
  mondrian_tool(lock_test tests/lock_test.c)
  mondrian_tool(rekey_test tests/rekey_test.c)
  mondrian_tool(mondrian_example_loopback examples/loopback.c)
  target_link_libraries(lock_test PRIVATE mondrian_chansim)
  target_link_libraries(rekey_test PRIVATE mondrian_chansim)

  include(CTest)
  if(BUILD_TESTING)
    # The C library against reference vectors from the Python original.
    add_test(NAME reference_vectors
             COMMAND test_mondrian "${MONDRIAN_WEIGHTS}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/testdata")
    set_tests_properties(reference_vectors PROPERTIES PASS_REGULAR_EXPRESSION "PASS" FAIL_REGULAR_EXPRESSION "FAIL")
    add_test(NAME reference_vectors_lite
             COMMAND test_mondrian "${CMAKE_CURRENT_SOURCE_DIR}/weights/mondrian_lite.bin" "${CMAKE_CURRENT_SOURCE_DIR}/tests/testdata_lite")
    set_tests_properties(reference_vectors_lite PROPERTIES PASS_REGULAR_EXPRESSION "PASS" FAIL_REGULAR_EXPRESSION "FAIL")
    # The library example, streaming in 20 ms blocks.
    add_test(NAME example_loopback
             COMMAND mondrian_example_loopback "${MONDRIAN_WEIGHTS}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/testdata/speech.f32"
                     "${CMAKE_CURRENT_BINARY_DIR}/loopback_out.f32")
    # WAV in, over the air (no channel), WAV out: the receiver must lock and read the callsign.
    add_test(NAME wav_round_trip
             COMMAND ${CMAKE_COMMAND}
               -DCLI=$<TARGET_FILE:mondrian_cli>
               -DWEIGHTS=${MONDRIAN_WEIGHTS}
               -DSPEECH=${CMAKE_CURRENT_SOURCE_DIR}/examples/speech.wav
               -DWORK=${CMAKE_CURRENT_BINARY_DIR}/round_trip
               -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/round_trip.cmake)
  endif()
endif()

# ---------------------------------------------------------------- desktop app
if(MONDRIAN_BUILD_APP)
  add_subdirectory(desktop_app)
endif()

# -------------------------------------------------------------------- install
# Components, so the Windows installer can offer them separately:
#   runtime  the model and the documentation (always installed)
#   app      the desktop app (desktop_app/CMakeLists.txt)
#   tools    the command-line tool
#   dev      header and libraries, for your own programs
include(GNUInstallDirs)
install(TARGETS mondrian ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev)
if(MONDRIAN_SHARED)
  install(TARGETS mondrian_shared
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT dev
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev)
endif()
install(FILES include/mondrian.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT dev)
if(MONDRIAN_BUILD_TOOLS)
  install(TARGETS mondrian_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT tools)
endif()
# The weights: beside the programs on Windows, in share/ on Linux, inside the
# app bundle on macOS (see desktop_app/), or in share/ when there is no app.
if(WIN32)
  install(FILES "${MONDRIAN_WEIGHTS}" DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT runtime)
elseif(NOT APPLE OR NOT MONDRIAN_BUILD_APP)
  install(FILES "${MONDRIAN_WEIGHTS}" DESTINATION ${CMAKE_INSTALL_DATADIR}/mondrian COMPONENT runtime)
endif()
install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DOCDIR} COMPONENT runtime)
install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs COMPONENT runtime)

# Programs built with MinGW GCC need its runtime DLLs unless linked statically.
if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  if(TARGET mondrian_cli)
    target_link_options(mondrian_cli PRIVATE -static)
  endif()
endif()
# Programs built with Visual C++ need its runtime DLLs: ship them alongside.
if(MSVC)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT runtime)
  include(InstallRequiredSystemLibraries)
endif()

if(MONDRIAN_TOP_LEVEL)
  set(CPACK_PACKAGE_NAME "mondrian")
  set(CPACK_PACKAGE_VENDOR "Mondrian")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
  set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/ibelinp/mondrian-vocoder")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "Mondrian")
  set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
  set(CPACK_STRIP_FILES ON)

  # Windows installer (NSIS). cpack -G NSIS makes it; by default it is made
  # whenever NSIS is installed, beside the ZIP.
  set(CPACK_NSIS_PACKAGE_NAME "Mondrian")
  set(CPACK_NSIS_DISPLAY_NAME "Mondrian ${PROJECT_VERSION}")
  set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "Mondrian")
  set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
  set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/desktop_app/platform/windows/mondrian.ico")
  set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/desktop_app/platform/windows/mondrian.ico")
  set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\mondrian-desktop.exe")
  set(CPACK_NSIS_URL_INFO_ABOUT "${CPACK_PACKAGE_HOMEPAGE_URL}")
  set(CPACK_NSIS_HELP_LINK "${CPACK_PACKAGE_HOMEPAGE_URL}/tree/main/docs")
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
  set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)
  set(CPACK_NSIS_COMPRESSOR "/SOLID lzma")
  set(CPACK_NSIS_BRANDING_TEXT " ")
  if(MONDRIAN_BUILD_APP)
    # Start menu entry, optional desktop icon, and "Run Mondrian" at the end.
    set(CPACK_PACKAGE_EXECUTABLES "mondrian-desktop" "Mondrian")
    set(CPACK_CREATE_DESKTOP_LINKS "mondrian-desktop")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "mondrian-desktop.exe")
  endif()
  set(CPACK_NSIS_MENU_LINKS "${CPACK_PACKAGE_HOMEPAGE_URL}/tree/main/docs" "Mondrian documentation")
  # The options page: add bin\ to PATH (for the command-line tool), desktop icon.
  set(CPACK_NSIS_MODIFY_PATH ON)

  if(WIN32)
    set(_pf86 "ProgramFiles(x86)")
    find_program(MONDRIAN_MAKENSIS makensis
      PATHS "$ENV{${_pf86}}/NSIS" "$ENV{ProgramFiles}/NSIS" "$ENV{LOCALAPPDATA}/Programs/NSIS")
    if(MONDRIAN_MAKENSIS)
      set(CPACK_GENERATOR NSIS ZIP)
    else()
      set(CPACK_GENERATOR ZIP)
    endif()
  elseif(APPLE)
    set(CPACK_GENERATOR ZIP)
  else()
    set(CPACK_GENERATOR TGZ)
  endif()
  # Archives get everything in one tree; the installer offers the components.
  set(CPACK_ARCHIVE_COMPONENT_INSTALL OFF)
  set(CPACK_COMPONENTS_ALL runtime dev)
  if(MONDRIAN_BUILD_APP)
    list(APPEND CPACK_COMPONENTS_ALL app)
  endif()
  if(MONDRIAN_BUILD_TOOLS)
    list(APPEND CPACK_COMPONENTS_ALL tools)
  endif()
  include(CPack)

  cpack_add_component(runtime DISPLAY_NAME "Model and documentation"
    DESCRIPTION "The trained networks (15 MB) and the documentation. Needed by everything else."
    REQUIRED)
  cpack_add_component(app DISPLAY_NAME "Desktop app"
    DESCRIPTION "Mondrian for your radio, with a simulated HF channel to try it without one."
    DEPENDS runtime)
  cpack_add_component(tools DISPLAY_NAME "Command-line tool"
    DESCRIPTION "mondrian.exe: send and receive WAV files."
    DEPENDS runtime)
  cpack_add_component(dev DISPLAY_NAME "Library for developers"
    DESCRIPTION "mondrian.h and the library, to use Mondrian in your own programs."
    DISABLED)
endif()
