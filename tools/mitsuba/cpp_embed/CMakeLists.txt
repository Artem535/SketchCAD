cmake_minimum_required(VERSION 3.24)
project(sketchcad_mitsuba_embed LANGUAGES CXX)

set(MITSUBA_SOURCE "" CACHE PATH "Mitsuba 3 source tree (headers)")
set(MITSUBA_BUILD "" CACHE PATH "Mitsuba 3 source build directory")
if(NOT MITSUBA_SOURCE OR NOT MITSUBA_BUILD)
  message(FATAL_ERROR "Set -DMITSUBA_SOURCE=<mitsuba3 source> and -DMITSUBA_BUILD=<source build>")
endif()

find_package(ZLIB REQUIRED)

add_executable(mitsuba_embed mitsuba_embed.cpp)
target_compile_features(mitsuba_embed PRIVATE cxx_std_17)
target_compile_definitions(mitsuba_embed PRIVATE MI_ENABLE_EMBREE=1 LITTLE_ENDIAN)
# These flags mirror Mitsuba's own target. In particular, -march=native is
# required for the current header/library ABI pairing.
target_compile_options(mitsuba_embed PRIVATE
  -O3 -DNDEBUG -std=gnu++17 -fPIE -fvisibility=default -march=native
  -Wall -Wextra -Wno-unused-local-typedefs -fno-math-errno
  -ffp-contract=fast -fno-trapping-math -mtls-dialect=gnu2
  -Wdouble-promotion -fno-strict-aliasing)
target_include_directories(mitsuba_embed PRIVATE
  "${MITSUBA_SOURCE}/include"
  "${MITSUBA_BUILD}/include"
  "${MITSUBA_SOURCE}/ext/tinyformat"
  "${MITSUBA_SOURCE}/ext/embree/include"
  "${MITSUBA_SOURCE}/ext/nanobind/ext/robin_map/include"
  "${MITSUBA_SOURCE}/ext/struct-jit/include"
  "${MITSUBA_SOURCE}/ext/drjit/include"
  "${MITSUBA_SOURCE}/ext/drjit/ext/drjit-core/include"
  "${MITSUBA_SOURCE}/ext/drjit/ext/drjit-core/ext/lz4"
  "${MITSUBA_SOURCE}/ext/drjit/ext/drjit-core/ext/nanothread/include")
target_link_libraries(mitsuba_embed PRIVATE
  "${MITSUBA_BUILD}/libmitsuba.so"
  "${MITSUBA_BUILD}/libpugixml.so"
  "${MITSUBA_BUILD}/libpng-mitsuba.so"
  "${MITSUBA_BUILD}/libjpeg-mitsuba.so"
  "${MITSUBA_BUILD}/libIlmImf-mitsuba.so"
  "${MITSUBA_BUILD}/libImath-mitsuba.so"
  "${MITSUBA_BUILD}/libHalf-mitsuba.so"
  "${MITSUBA_BUILD}/libIexMath-mitsuba.so"
  "${MITSUBA_BUILD}/libIlmThread-mitsuba.so"
  "${MITSUBA_BUILD}/libIex-mitsuba.so"
  "${MITSUBA_BUILD}/libstruct-jit.so"
  "${MITSUBA_BUILD}/ext/drjit/drjit/libdrjit-extra.so"
  "${MITSUBA_BUILD}/ext/drjit/drjit/libdrjit-core.so"
  "${MITSUBA_BUILD}/libnanothread.so"
  "${MITSUBA_BUILD}/libembree3.so"
  ZLIB::ZLIB dl m)
set_target_properties(mitsuba_embed PROPERTIES
  BUILD_RPATH "${MITSUBA_BUILD};${MITSUBA_BUILD}/ext/drjit/drjit")
