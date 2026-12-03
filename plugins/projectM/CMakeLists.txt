# SPDX-License-Identifier: LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.25)
project(ZPAudVizProjectM VERSION 1.0 LANGUAGES C CXX)
include(FetchContent)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(BUILD_SHARED_LIBS OFF)
set(ENABLE_SYSTEM_PROJECTM_EVAL OFF)
set(ENABLE_PLAYLIST OFF)
set(ENABLE_SDL_UI OFF)
set(BUILD_TESTING OFF)
set(BUILD_BENCHMARKS OFF)
set(ENABLE_INSTALL OFF)
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
FetchContent_Declare(zpglew URL "${CMAKE_CURRENT_SOURCE_DIR}/vendor/glew-2.2.0.tgz"
    URL_HASH SHA256=d4fc82893cfb00109578d0a1a2337fb8ca335b3ceccf97b97e5cc7f08e4353e1 SOURCE_SUBDIR unused)
FetchContent_MakeAvailable(zpglew)
add_library(zp_glew STATIC "${zpglew_SOURCE_DIR}/src/glew.c")
target_compile_definitions(zp_glew PUBLIC GLEW_STATIC)
target_include_directories(zp_glew PUBLIC "${zpglew_SOURCE_DIR}/include")
target_link_libraries(zp_glew PUBLIC opengl32)
add_library(GLEW::glew_s ALIAS zp_glew)
FetchContent_Declare(zplibprojectm URL "${CMAKE_CURRENT_SOURCE_DIR}/vendor/libprojectM-4.1.8.tar.gz"
    URL_HASH SHA256=f72135e8b8e5fd807f908537255b41ac7ba4830309265e830cb756535487239e)
# Upstream generates its public version header from the top-level project's
# version. Scope its release metadata to the dependency even for standalone builds.
block(PROPAGATE zplibprojectm_SOURCE_DIR)
  set(CMAKE_PROJECT_VERSION "4.1.8")
  set(CMAKE_PROJECT_VERSION_MAJOR 4)
  set(CMAKE_PROJECT_VERSION_MINOR 1)
  set(CMAKE_PROJECT_VERSION_PATCH 8)
  set(CMAKE_DISABLE_FIND_PACKAGE_Git TRUE)
  set(PROJECTM_VCS_VERSION "v4.1.8" CACHE STRING "Vendored projectM release" FORCE)
  FetchContent_MakeAvailable(zplibprojectm)
endblock()
set(clock_patch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MediaClock.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${clock_patch}")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${clock_patch}"
    WORKING_DIRECTORY "${zplibprojectm_SOURCE_DIR}" COMMAND_ERROR_IS_FATAL ANY)
add_library(ZPAudVizProjectM SHARED Plugin.cpp)
target_compile_definitions(ZPAudVizProjectM PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(ZPAudVizProjectM PRIVATE projectM libprojectM::API zp_glew user32 gdi32)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(arch x64)
else()
  set(arch x86)
endif()
set(pack "${CMAKE_BINARY_DIR}/Plugins/projectM")
set_target_properties(ZPAudVizProjectM PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${pack}/${arch}")
set(bundled_presets "presets/Resonant Tide.milk" "presets/Memories of Green.milk")
set(source_files CMakeLists.txt Plugin.cpp PluginApi.h README.md LICENSE Preset-Licenses.txt
    cmake/FindGLEW.cmake cmake/MediaClock.cmake ${bundled_presets}
    vendor/glew-2.2.0.tgz vendor/libprojectM-4.1.8.tar.gz vendor/GLM-COPYING.txt vendor/Apache-2.0.txt)
add_custom_command(OUTPUT "${pack}/projectM-source.zip"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${pack}"
  COMMAND "${CMAKE_COMMAND}" -E tar cf "${pack}/projectM-source.zip" --format=zip -- ${source_files}
  DEPENDS ${source_files} WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
add_custom_target(stage_projectm_pack ALL DEPENDS "${pack}/projectM-source.zip"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${pack}/presets" "${pack}/notices"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${bundled_presets} "${pack}/presets/"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different LICENSE README.md Preset-Licenses.txt "${pack}/"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${zpglew_SOURCE_DIR}/LICENSE.txt" "${pack}/notices/GLEW.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/vendor/GLM-COPYING.txt" "${pack}/notices/GLM.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${zplibprojectm_SOURCE_DIR}/COPYING" "${pack}/notices/projectM.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${zplibprojectm_SOURCE_DIR}/vendor/hlslparser/LICENSE" "${pack}/notices/HLSLParser.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${zplibprojectm_SOURCE_DIR}/vendor/projectm-eval/LICENSE.md" "${pack}/notices/projectm-eval.md"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/vendor/Apache-2.0.txt" "${pack}/notices/Apache-2.0.txt"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
add_dependencies(ZPAudVizProjectM stage_projectm_pack)
