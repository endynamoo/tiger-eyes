# SPDX-License-Identifier: GPL-2.0-or-later
# The launcher (README.md). From this folder:
#   cmake -S . -B build -DOPENXR_INCLUDE=<a folder with openxr/openxr.h>
#   cmake --build build --config Release -j 4
#   ctest --test-dir build -C Release --output-on-failure
# Nothing is fetched. Without OPENXR_INCLUDE it builds too, and then cannot ask whether a headset is there (the game still asks by itself).
# The guards and the self-test helper are after RubiconVR's CMakeLists.txt and cmake/TrustedFiles.cmake (MIT, same author, LICENSE-MIT.txt).
cmake_minimum_required(VERSION 3.25)
include(Name.cmake)
project(own_launcher LANGUAGES CXX RC)
if(NOT MSVC)
    message(FATAL_ERROR "The launcher is built with Visual C++ on Windows.")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static: the program needs nothing installed
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(config RELEASE DEBUG RELWITHDEBINFO)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/bin")
endforeach()

# --- The version: -DOWN_VERSION=x.y.z (x.y.z-rcN); without it a development build ----------------------------------------------------------------
set(OWN_VERSION "0.0.1" CACHE STRING "The version")
set(OWN_COMMIT "" CACHE STRING "The commit built (empty: from git)")
if(OWN_COMMIT STREQUAL "")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=7 HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE OWN_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
endif()
string(REGEX MATCHALL "[0-9]+" OWN_PARTS "${OWN_VERSION}")
list(APPEND OWN_PARTS 0 0 0 0)
list(SUBLIST OWN_PARTS 0 4 OWN_PARTS)
list(JOIN OWN_PARTS "," OWN_RC_VERSION)
list(JOIN OWN_PARTS "." OWN_MANIFEST_VERSION)
message(STATUS "${OWN_NAME} ${OWN_VERSION} (${OWN_COMMIT})")
set(GENERATED "${CMAKE_BINARY_DIR}/generated")
configure_file(src/name.h.in "${GENERATED}/name.h" @ONLY)
configure_file(src/Launcher.manifest.in "${GENERATED}/own.manifest" @ONLY NEWLINE_STYLE LF)

# --- How it is built, so that Windows and virus scanners see what it is: guarded calls, DLLs from System32 only, the same file from the same source ----
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}" OWN_NATIVE_SOURCE)
file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}" OWN_NATIVE_BUILD)
function(own_build target)
    target_include_directories(${target} PRIVATE src "${GENERATED}")
    target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/permissive-;/utf-8;/W4;/guard:cf;/sdl>"
        "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release>>:/Brepro;/experimental:deterministic;/pathmap:${OWN_NATIVE_BUILD}=build;/pathmap:${OWN_NATIVE_SOURCE}=.>")
    target_link_options(${target} PRIVATE /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /guard:cf /DEPENDENTLOADFLAG:0x800 /CETCOMPAT "/PDBALTPATH:%_PDB%" "$<$<CONFIG:Release>:/Brepro;/RELEASE;/INCREMENTAL:NO>")
endfunction()

# --- The icon is drawn by the launcher's own drawing code ------------------------------------------------------------------------------------------------
add_executable(make_icon tools/MakeIcon.cpp src/kit/Canvas2D.cpp)
own_build(make_icon)
target_link_libraries(make_icon PRIVATE d2d1 dwrite windowscodecs ole32 user32)
add_custom_command(OUTPUT "${GENERATED}/own.ico" COMMAND make_icon "${GENERATED}/own.ico" "${GENERATED}/icon-preview.png" DEPENDS make_icon VERBATIM)

# --- The launcher -------------------------------------------------------------------------------------------------------------------------------------------
set(OWN_CORE src/Win.cpp src/Facts.cpp src/Headset.cpp src/Session.cpp src/Report.cpp)
set(OWN_LIBS shell32 ole32 advapi32 user32 gdi32 iphlpapi ws2_32)
add_executable(launcher WIN32 src/Launcher.cpp src/Pages.cpp src/Shell.cpp src/kit/Canvas2D.cpp ${OWN_CORE} src/Launcher.rc "${GENERATED}/own.ico" "${GENERATED}/own.manifest")
own_build(launcher)
set_source_files_properties(src/Launcher.rc PROPERTIES OBJECT_DEPENDS "${GENERATED}/own.ico")
target_include_directories(launcher PRIVATE "${GENERATED}")
target_link_libraries(launcher PRIVATE ${OWN_LIBS} d2d1 dwrite windowscodecs dwmapi uuid)
target_link_options(launcher PRIVATE /MANIFEST:EMBED)
set_target_properties(launcher PROPERTIES OUTPUT_NAME "${OWN_SHORT}")
set(OPENXR_INCLUDE "$ENV{OPENXR_INCLUDE}" CACHE PATH "A folder with openxr/openxr.h")
if(OPENXR_INCLUDE AND EXISTS "${OPENXR_INCLUDE}/openxr/openxr.h")
    set_source_files_properties(src/Headset.cpp PROPERTIES COMPILE_DEFINITIONS OWN_OPENXR INCLUDE_DIRECTORIES "${OPENXR_INCLUDE}")
else()
    message(STATUS "No OPENXR_INCLUDE: this build cannot ask for a headset")
endif()

# --- The self-tests: programs that say "ok" or "FAIL" for each thing and end with 0 or 1 ------------------------------------------------------------------
enable_testing()
function(own_selftest name)
    add_executable(${name} tests/${name}.cpp ${ARGN})
    own_build(${name})
    target_compile_definitions(${name} PRIVATE OWN_SOURCE_DIR=L"${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME ${name} COMMAND ${name})
endfunction()
own_selftest(settings_selftest)
own_selftest(plan_selftest)
own_selftest(runlog_selftest)
own_selftest(checks_selftest)
own_selftest(kit_selftest)
own_selftest(pages_selftest)
own_selftest(scrub_selftest)
own_selftest(zip_write_selftest)
own_selftest(canvas_selftest src/kit/Canvas2D.cpp)
target_link_libraries(canvas_selftest PRIVATE d2d1 dwrite windowscodecs ole32 user32)
# The keeper with a made-up release: tests/StandIn.cpp plays PowerShell, the start script, the servers, the game and Python.
add_executable(stand_in tests/StandIn.cpp)
own_build(stand_in)
target_link_libraries(stand_in PRIVATE shell32)
own_selftest(session_selftest ${OWN_CORE})
target_link_libraries(session_selftest PRIVATE ${OWN_LIBS})
add_dependencies(session_selftest stand_in launcher)
target_compile_definitions(session_selftest PRIVATE OWN_STAND_IN=L"$<TARGET_FILE:stand_in>" OWN_LAUNCHER=L"$<TARGET_FILE:launcher>")
# Every page and every stage drawn at three sizes: nothing may be cut off.
add_test(NAME every_page_fits COMMAND launcher --shot all "${CMAKE_BINARY_DIR}/shots")
