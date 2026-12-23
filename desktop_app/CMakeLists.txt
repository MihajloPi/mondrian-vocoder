# Mondrian desktop application: Dear ImGui (docking branch) on GLFW + OpenGL 3,
# audio through miniaudio (WASAPI / Core Audio / ALSA, PulseAudio, JACK).
enable_language(CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(MONDRIAN_IMGUI_VERSION "v1.91.8-docking" CACHE STRING "Dear ImGui tag (docking branch)")
set(MONDRIAN_GLFW_VERSION "3.4" CACHE STRING "GLFW release")
set(MONDRIAN_MINIAUDIO_VERSION "0.11.21" CACHE STRING "miniaudio release")

# ---------------------------------------------------------------------- GLFW
option(MONDRIAN_SYSTEM_GLFW "Use an installed GLFW 3 instead of downloading it" OFF)
if(MONDRIAN_SYSTEM_GLFW)
  find_package(glfw3 3.3 REQUIRED)
else()
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  # X11 only by default (runs under XWayland too); -DGLFW_BUILD_WAYLAND=ON adds native Wayland.
  if(NOT DEFINED GLFW_BUILD_WAYLAND)
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "Build GLFW with Wayland support")
  endif()
  FetchContent_Declare(glfw
    URL https://github.com/glfw/glfw/releases/download/${MONDRIAN_GLFW_VERSION}/glfw-${MONDRIAN_GLFW_VERSION}.zip)
  FetchContent_MakeAvailable(glfw)
endif()

# ------------------------------------------------- Dear ImGui, docking branch
# SOURCE_SUBDIR points nowhere: only the sources are wanted, not their CMake files.
FetchContent_Declare(imgui
  URL https://github.com/ocornut/imgui/archive/refs/tags/${MONDRIAN_IMGUI_VERSION}.tar.gz
  SOURCE_SUBDIR _none_)
FetchContent_MakeAvailable(imgui)

find_package(OpenGL REQUIRED)
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
# The demo window passes __FILE__ around: keep the build machine's folders out of
# the program.
if(MSVC)
  file(TO_NATIVE_PATH "${imgui_SOURCE_DIR}/" MONDRIAN_IMGUI_NATIVE_DIR)
  target_compile_options(imgui PRIVATE "/d1trimfile:${MONDRIAN_IMGUI_NATIVE_DIR}")
else()
  target_compile_options(imgui PRIVATE "-ffile-prefix-map=${imgui_SOURCE_DIR}/=")
endif()
target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

# ----------------------------------------------------------------- miniaudio
FetchContent_Declare(miniaudio
  URL https://github.com/mackron/miniaudio/archive/refs/tags/${MONDRIAN_MINIAUDIO_VERSION}.tar.gz
  SOURCE_SUBDIR _none_)
FetchContent_MakeAvailable(miniaudio)

add_library(miniaudio STATIC src/miniaudio_impl.c)
target_include_directories(miniaudio PUBLIC ${miniaudio_SOURCE_DIR})
target_compile_definitions(miniaudio PUBLIC MA_NO_ENGINE MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER MA_NO_GENERATION)
if(MSVC)
  target_compile_options(miniaudio PRIVATE /O2 /W0)
else()
  target_compile_options(miniaudio PRIVATE -O2 -w)
endif()
find_package(Threads REQUIRED)
target_link_libraries(miniaudio PUBLIC Threads::Threads)
if(APPLE)
  # Link Core Audio directly instead of loading it at run time.
  target_compile_definitions(miniaudio PUBLIC MA_NO_RUNTIME_LINKING)
  target_link_libraries(miniaudio PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
  target_link_libraries(miniaudio PUBLIC ${CMAKE_DL_LIBS} m)
endif()

# ---------------------------------------------------------------------- app
set(APP_SOURCES
  src/main.cpp
  src/ui.cpp include/ui.h
  src/engine.cpp include/engine.h
  include/ring.h
  src/ptt.cpp include/ptt.h
  src/settings.cpp include/settings.h)

set(MONDRIAN_EXAMPLE "${PROJECT_SOURCE_DIR}/examples/speech.wav")

if(WIN32)
  # Icon and version information.
  set(MONDRIAN_ICON "${CMAKE_CURRENT_SOURCE_DIR}/platform/windows/mondrian.ico")
  configure_file(platform/windows/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
  if(MSVC)
    list(APPEND APP_SOURCES platform/windows/mondrian.manifest "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
  else()
    # MinGW: windres compiles the manifest in. check_language() can name a
    # windres that is not there, so look for the program itself.
    if(NOT CMAKE_RC_COMPILER)
      include(CheckLanguage)
      check_language(RC)
    endif()
    if(CMAKE_RC_COMPILER AND IS_ABSOLUTE "${CMAKE_RC_COMPILER}" AND EXISTS "${CMAKE_RC_COMPILER}")
      set(MONDRIAN_RC_PROGRAM "${CMAKE_RC_COMPILER}")
    elseif(CMAKE_RC_COMPILER)
      find_program(MONDRIAN_RC_PROGRAM NAMES "${CMAKE_RC_COMPILER}")
    endif()
    if(MONDRIAN_RC_PROGRAM)
      enable_language(RC)
      list(APPEND APP_SOURCES platform/windows/mondrian.rc "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
    else()
      message(STATUS "No resource compiler: building without the icon and the UTF-8 manifest (non-ASCII paths may fail)")
    endif()
  endif()
endif()

if(APPLE)
  set_source_files_properties("${MONDRIAN_WEIGHTS}" "${MONDRIAN_EXAMPLE}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  list(APPEND APP_SOURCES "${MONDRIAN_WEIGHTS}" "${MONDRIAN_EXAMPLE}")
endif()

add_executable(mondrian_app WIN32 MACOSX_BUNDLE ${APP_SOURCES})
target_include_directories(mondrian_app PRIVATE include)
target_link_libraries(mondrian_app PRIVATE mondrian mondrian_chansim imgui miniaudio)
if(WIN32)
  target_link_libraries(mondrian_app PRIVATE shell32 ole32)
endif()
target_compile_definitions(mondrian_app PRIVATE
  MONDRIAN_VERSION="${PROJECT_VERSION}"
  $<$<BOOL:${APPLE}>:GL_SILENCE_DEPRECATION>)
if(MSVC)
  target_compile_options(mondrian_app PRIVATE /W3 /utf-8)
  target_compile_definitions(mondrian_app PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  target_link_options(mondrian_app PRIVATE /ENTRY:mainCRTStartup)
else()
  target_compile_options(mondrian_app PRIVATE -Wall -Wextra)
endif()

# Not "Mondrian" beside the "mondrian" command-line tool: Windows would see one file.
if(APPLE)
  set(MONDRIAN_APP_NAME "Mondrian")
else()
  set(MONDRIAN_APP_NAME "mondrian-desktop")
endif()
set_target_properties(mondrian_app PROPERTIES
  OUTPUT_NAME "${MONDRIAN_APP_NAME}"
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/platform/macos/Info.plist.in"
  MACOSX_BUNDLE_BUNDLE_NAME "Mondrian"
  MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.mondrian-vocoder"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

# Weights and the example clip next to the program, so the build folder runs as
# it is and can be zipped. No path of this machine is compiled in.
if(NOT APPLE)
  add_custom_command(TARGET mondrian_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MONDRIAN_WEIGHTS}" "$<TARGET_FILE_DIR:mondrian_app>/mondrian.bin"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:mondrian_app>/example"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MONDRIAN_EXAMPLE}" "$<TARGET_FILE_DIR:mondrian_app>/example/speech.wav")
endif()

if(BUILD_TESTING)
  add_test(NAME desktop_engine COMMAND mondrian_app --self-test "${PROJECT_SOURCE_DIR}/examples/speech.wav"
                                                   --weights "${MONDRIAN_WEIGHTS}")
  set_tests_properties(desktop_engine PROPERTIES PASS_REGULAR_EXPRESSION "PASS" FAIL_REGULAR_EXPRESSION "FAIL" TIMEOUT 60)
endif()

include(GNUInstallDirs)
install(TARGETS mondrian_app
  BUNDLE DESTINATION . COMPONENT app
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT app)
if(WIN32)
  install(FILES "${MONDRIAN_EXAMPLE}" DESTINATION ${CMAKE_INSTALL_BINDIR}/example COMPONENT app)
elseif(NOT APPLE)
  install(FILES "${MONDRIAN_EXAMPLE}" DESTINATION ${CMAKE_INSTALL_DATADIR}/mondrian COMPONENT app)
  install(FILES platform/linux/mondrian.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT app)
endif()
