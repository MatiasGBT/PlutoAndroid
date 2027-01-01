# libruntime.so and the loader for adb. tests/runtime/run.py runs this.
# Needs -DRECOMP_NSO=path: the imports that need a stub come from it, or from the list imports.txt.
cmake_minimum_required(VERSION 3.22)
project(pluto_runtime CXX ASM)

set(RECOMP_NSO "" CACHE FILEPATH "NSO whose imports are implemented, or list of them")
if(NOT EXISTS "${RECOMP_NSO}")
  message(FATAL_ERROR "missing -DRECOMP_NSO=path/to/main")
endif()
set(RECOMP_EXTRA_SOURCES "" CACHE STRING "Additional sources; only for tests")
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -Werror)

set(TOOLS ${CMAKE_CURRENT_SOURCE_DIR}/../tools)
set(STUBS ${CMAKE_CURRENT_BINARY_DIR}/stubs.S)
add_custom_command(
  OUTPUT ${STUBS}
  COMMAND Python3::Interpreter ${TOOLS}/recomp/stubs.py ${RECOMP_NSO} ${STUBS}
  DEPENDS ${RECOMP_NSO} ${TOOLS}/recomp/stubs.py ${TOOLS}/recomp/recomp.py ${TOOLS}/nso/nso.py
  VERBATIM)

# The shaders of the last pass, with the compiler of the NDK.
file(GLOB GLSLC ${CMAKE_ANDROID_NDK}/shader-tools/*/glslc* ${ANDROID_NDK}/shader-tools/*/glslc*)
list(GET GLSLC 0 GLSLC)
foreach(SHADER overlay.vert overlay.frag picture.vert picture.frag)
  set(SPIRV ${CMAKE_CURRENT_BINARY_DIR}/${SHADER}.inc)
  add_custom_command(OUTPUT ${SPIRV}
    COMMAND ${GLSLC} -O -mfmt=c -o ${SPIRV} ${CMAKE_CURRENT_SOURCE_DIR}/src/${SHADER}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${SHADER} VERBATIM)
  list(APPEND SHADERS ${SPIRV})
endforeach()

# Every new file in src/ joins the build by itself.
file(GLOB SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.S)
add_library(runtime SHARED ${SOURCES} recomp_abi.S ${STUBS} ${SHADERS} ${RECOMP_EXTRA_SOURCES})
target_include_directories(runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
                           PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(runtime PRIVATE aaudio log vulkan)
target_link_options(runtime PRIVATE -Wl,-z,defs
  -Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/cxx_aliases.ld
  -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/libruntime.map)
set_target_properties(runtime PROPERTIES
  LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libruntime.map;${CMAKE_CURRENT_SOURCE_DIR}/cxx_aliases.ld")

add_executable(loader loader/loader.cpp loader/window.cpp ../android/controls.cpp ../android/gamepad.cpp ../android/touch.cpp)
target_link_libraries(loader PRIVATE runtime mediandk)
target_link_options(loader PRIVATE -Wl,-rpath,$ORIGIN)

add_executable(touch_test ../tests/runtime/touch_test.cpp ../android/touch.cpp ../android/gamepad.cpp)
target_link_libraries(touch_test PRIVATE runtime)
target_link_options(touch_test PRIVATE -Wl,-rpath,$ORIGIN)

# The native part of the app; tools/build_apk.py packs it.
add_library(app SHARED ../android/app.cpp ../android/controls.cpp ../android/gamepad.cpp ../android/touch.cpp)
target_link_libraries(app PRIVATE runtime android)
