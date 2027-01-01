# The converter of textures, with the source of astcenc, which is not in the repo:
# -DASTCENC=folder of astc-encoder 5.7.1
cmake_minimum_required(VERSION 3.22)
project(pluto_convert CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT EXISTS "${ASTCENC}/Source/astcenc.h")
  message(FATAL_ERROR "missing -DASTCENC=folder with the source of astcenc")
endif()

file(GLOB ENCODER ${ASTCENC}/Source/astcenc_*.cpp)
add_library(astcenc STATIC ${ENCODER})
target_include_directories(astcenc SYSTEM PUBLIC ${ASTCENC}/Source)
target_compile_definitions(astcenc PRIVATE ASTCENC_NEON=1 ASTCENC_SVE=0 ASTCENC_SSE=0 ASTCENC_AVX=0 ASTCENC_POPCNT=0 ASTCENC_F16C=0)
# Without joining operations, the result is the same on every processor: that of the PC too.
target_compile_options(astcenc PRIVATE -O3 -ffp-contract=off -fno-math-errno -fno-unsafe-math-optimizations)

add_library(textures STATIC bc7.cpp lz4.cpp textures.cpp)
target_compile_options(textures PRIVATE -O3 -Wall -Wextra -Werror)
target_link_libraries(textures PUBLIC astcenc)

add_library(convert SHARED jni.cpp)
target_compile_options(convert PRIVATE -Wall -Wextra -Werror -Wno-missing-field-initializers)
target_link_libraries(convert PRIVATE textures vulkan)
target_link_options(convert PRIVATE -Wl,-z,defs -Wl,--exclude-libs,ALL)

add_executable(convert_textures main.cpp)
target_link_libraries(convert_textures PRIVATE textures)
