cmake_minimum_required(VERSION 3.20)
project(MiniPNG LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release)
endif()

# Every executable lands in Bin, without a per configuration subfolder.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY $<1:${CMAKE_SOURCE_DIR}/Bin>)

# Static runtime for every target, including the fetched library, so the executables need no redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Zopfli ships LodePNG and ZopfliPNG. Only the sources are fetched, its own CMakeLists is skipped.
include(FetchContent)
FetchContent_Declare(zopfli URL https://github.com/google/zopfli/archive/refs/tags/zopfli-1.0.3.tar.gz SOURCE_SUBDIR None)
FetchContent_MakeAvailable(zopfli)

set(ZOPFLI_DIR ${zopfli_SOURCE_DIR}/src)
add_library(Zopfli STATIC ${ZOPFLI_DIR}/zopfli/blocksplitter.c ${ZOPFLI_DIR}/zopfli/cache.c ${ZOPFLI_DIR}/zopfli/deflate.c ${ZOPFLI_DIR}/zopfli/hash.c ${ZOPFLI_DIR}/zopfli/katajainen.c ${ZOPFLI_DIR}/zopfli/lz77.c ${ZOPFLI_DIR}/zopfli/squeeze.c ${ZOPFLI_DIR}/zopfli/tree.c ${ZOPFLI_DIR}/zopfli/util.c ${ZOPFLI_DIR}/zopfli/zlib_container.c ${ZOPFLI_DIR}/zopfli/gzip_container.c ${ZOPFLI_DIR}/zopflipng/zopflipng_lib.cc ${ZOPFLI_DIR}/zopflipng/lodepng/lodepng.cpp ${ZOPFLI_DIR}/zopflipng/lodepng/lodepng_util.cpp)
target_include_directories(Zopfli PUBLIC ${ZOPFLI_DIR}/zopflipng ${ZOPFLI_DIR}/zopflipng/lodepng)

add_library(Common STATIC Source/Common/Arguments.cpp Source/Common/Dithering.cpp Source/Common/Median.cpp Source/Common/Minify.cpp Source/Common/Utility.cpp)
target_include_directories(Common PUBLIC Source/Common)
target_link_libraries(Common PUBLIC Zopfli)
if(NOT WIN32)
	find_package(Threads REQUIRED)
	target_link_libraries(Common PUBLIC Threads::Threads)
endif()

add_executable(MiniPNG Source/MiniPNG/Main.cpp)
target_link_libraries(MiniPNG PRIVATE Common)

add_executable(Tests Source/Tests/Main.cpp)
target_link_libraries(Tests PRIVATE Common)

if(MSVC)
	target_compile_options(Common PUBLIC /utf-8 /W3)
	target_compile_definitions(Common PUBLIC _CRT_SECURE_NO_WARNINGS)
elseif(MINGW)
	target_link_options(Common PUBLIC -static)
endif()
