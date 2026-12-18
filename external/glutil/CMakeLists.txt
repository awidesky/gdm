# glutil - OpenGL utilities library
cmake_minimum_required(VERSION 3.24)
project(glutil
	VERSION ${GDM_VERSION}
	LANGUAGES C CXX
	HOMEPAGE_URL "https://github.com/awidesky/gdm"
)

file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/test" GLUTIL_TEST_DIR)
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/example" GLUTIL_EXAMPLE_DIR)
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/config.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/config.hpp
    @ONLY
)


# Library target
add_library(glutil)

# Use UTF-8 encoding
target_compile_options(glutil PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

# Target configuration for glutil
target_sources(glutil
  PUBLIC
    FILE_SET HEADERS
    BASE_DIRS include
    FILES
      include/glutil/shader.hpp
      include/glutil/inspector.hpp
      include/glutil/glutil.hpp
      include/glutil/path.hpp
      include/glutil/math.hpp
      include/glutil/logging.hpp
      include/glutil/texture.hpp
      include/glutil/model.hpp
      
      include/glutil/gl.hpp
      include/glutil/glToString.hpp
      
      include/glutil/debug.hpp
      include/glutil/debug_callback.hpp
      include/glutil/debug_stacktrace.hpp
      include/glutil/debug_info.hpp
      include/glutil/debug_snapshot.hpp
      include/glutil/debug_tracker.hpp
)

target_sources(glutil
  PRIVATE
    src/shader.cpp
    src/inspector.cpp
    src/glutil.cpp
    src/path.cpp
    src/texture.cpp
    src/model.cpp

    src/debug.cpp
    src/debug_callback.cpp
    src/debug_stacktrace.cpp
    src/debug_info.cpp
    src/debug_snapshot.cpp
    src/hashing.hpp
)

# Header-only libraries (fetched into ${GDM_EXTERNAL_DIR}/<name>-<tag>/)
gdm_fetch_files(
    NAME stb_image
    TAG 013ac3beddff3dbffafd5177e7972067cd2b5083    # v2.30 - stb has no versioned tag
    REPOSITORY https://github.com/nothings/stb
    FILES stb_image.h
    SHA256 594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3
    OUT_DIR GLUTIL_STB_IMAGE_HEADER_DIR
)

# Pinned to the last commit before upstream's 2026 rewrite, not to v2.0.1
# It has what model.cpp need (UTF-8 and long paths on Windows) at a quarter size of v2.0.1
# Upstream removed the C++ loader after v2.0.1, with no reason, so it won't be maintained
# (the impact would be close to none, since we use only some primitive, tested features).
# Since the author somehow thought that closing the issue tracker and charging $5,000
# for a "right to submit pull requests" is a good idea for his "open sourced project",
# there's no good way other than using the older commit.
gdm_fetch_files(
    NAME tiny_obj_loader
    TAG 71a40e4975939aed3f5237313b7ff55205631e84    # release branch, 2026-03-04 (after v2.0.0rc13)
    REPOSITORY https://github.com/tinyobjloader/tinyobjloader
    FILES tiny_obj_loader.h
    SHA256 73165cc932bc68e9b0c6e08846a1f5c4ad2be4afe6d84dcd18a85640272f3c92
    OUT_DIR GLUTIL_TINY_OBJ_LOADER_HEADER_DIR
)

gdm_fetch_files(
    NAME dds-ktx
    TAG 5560d77b4432843b42282867c3c464e18f685bf3  #v1.2.1
    REPOSITORY https://github.com/septag/dds-ktx
    FILES dds-ktx.h
    SHA256 f839ad8fba913dfb236808437f400d15a4bb57448fbd6fcbe225e0ff4362d11b
    OUT_DIR GLUTIL_DDSKTX_HEADER_DIR
)

target_include_directories(glutil PRIVATE
  ${GLUTIL_STB_IMAGE_HEADER_DIR}
  ${GLUTIL_TINY_OBJ_LOADER_HEADER_DIR}
  ${GLUTIL_DDSKTX_HEADER_DIR}
  
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_BINARY_DIR}
)

# Link the loader's leaves, never gdm::gdm: the glew-glad bridge links glutil,
# and glutil -> gdm -> deps -> loader -> gdm_glew_glad will be a static-archive cycle
# ("ld: warning: ignoring duplicate libraries" on macOS, and ld.bfd cannot link at all).
target_link_libraries(glutil PRIVATE
  gdm::opengl
  gdm::window
  gdm::math
)
if (GDM_GL_LOADER STREQUAL "glew-glad")
  target_link_libraries(glutil PRIVATE gdm_glewglad_glad)
else()
  target_link_libraries(glutil PRIVATE gdm::loader)
endif()

# src/debug_stacktrace.cpp uses cpptrace's formatter API and cpptrace::basename():
# both exist from 1.0.0 on and 0.x has none of it, so a lower version is a clear
# error here instead of a compile surprise in that file.
set(GLUTIL_CPPTRACE_MIN "1.0.0")
set(GLUTIL_CPPTRACE_VERSION "1.0.4" CACHE STRING "cpptrace version glutil is built against")
if(GLUTIL_CPPTRACE_VERSION VERSION_LESS ${GLUTIL_CPPTRACE_MIN})
  message(FATAL_ERROR
    "[glutil] cpptrace ${GLUTIL_CPPTRACE_VERSION} is too old for glutil's debug "
    "stack traces: ${GLUTIL_CPPTRACE_MIN} or newer is required. "
    "Raise GLUTIL_CPPTRACE_VERSION."
  )
endif()

# cpptrace is for debug-only EXCLUDE_FROM_ALL keeps it out of the "all" target,
# and glutil links it only for the configurations that compile the debug code,
# so release "all" build no longer compiles cpptrace and it's dependencies
# (possibly libdwarf and zstd), and it only builds when needed.
gdm_use_or_fetch_package(
  NAME cpptrace
  VERSION ${GLUTIL_CPPTRACE_VERSION}
  GIT_REPOSITORY https://github.com/jeremy-rifkin/cpptrace
  GIT_TAG v${GLUTIL_CPPTRACE_VERSION}
  CANDIDATE_TARGETS cpptrace::cpptrace
  EXCLUDE_FROM_ALL
)

target_link_libraries(glutil PRIVATE $<${_gdm_dbg}:cpptrace::cpptrace>)
unset(GLUTIL_CPPTRACE_MIN)

# C++ standard
target_compile_features(glutil PUBLIC cxx_std_17)

function(add_glutil_example TARGET_NAME)
    add_executable(${TARGET_NAME} ${ARGN})

    target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

    target_link_libraries(${TARGET_NAME} PRIVATE
        gdm::gdm
    )

    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE
            /W4 /utf-8
        )
    else()
        target_compile_options(${TARGET_NAME} PRIVATE
            -Wall -Wextra -Wpedantic
        )
    endif()

    set_target_properties(${TARGET_NAME} PROPERTIES
        FOLDER "GLUTIL_Examples"
    )
endfunction()

function(add_glutil_test TARGET_NAME TEST_NAME)
    add_executable(${TARGET_NAME} ${ARGN})

    target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

    target_link_libraries(${TARGET_NAME} PRIVATE
        gdm::gdm
    )

    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE
            /W4 /utf-8
        )
    else()
        target_compile_options(${TARGET_NAME} PRIVATE
            -Wall -Wextra -Wpedantic
        )
    endif()

    set_target_properties(${TARGET_NAME} PROPERTIES
        FOLDER "GLUTIL_Tests"
    )

    add_test(NAME ${TEST_NAME} COMMAND ${TARGET_NAME})
endfunction()

# Tests
if (GDM_BUILD_TESTS)
  # pathResolveTest has no GL dependency
  add_glutil_test(glutil_pathResolveTest
        PathResolveTest
        test/pathResolveTest.cpp
    )

  # modelLoaderTest loads OBJ files on the CPU only, so it needs no GL context either
  add_glutil_test(glutil_modelLoaderTest
        ModelLoaderTest
        test/modelLoaderTest.cpp
    )

  if (GDM_WINDOW_BACKEND STREQUAL "glfw" AND GDM_GL_LOADER STREQUAL "glad" AND GDM_USE_GLM)
    # shaderTest - needs GL context
    add_glutil_test(glutil_shaderTest
          ShaderTest
          test/shaderTest.cpp
    )

    # encodingCheck - benchmark
    add_glutil_test(glutil_encodingCheckBenchMark
          EncodingCheckBenchmark
          test/encodingCheck.cpp
    )
    target_compile_definitions(glutil_encodingCheckBenchMark PRIVATE GLUTIL_ENABLE_BENCHMARKS)
  else()
    message(STATUS "[glutil] shaderTest/encodingCheck skipped: require GDM_WINDOW_BACKEND=glfw, GDM_GL_LOADER=glad, and GDM_USE_GLM=ON")
  endif()
endif()

# Examples (require GLFW + GLAD + GLM, and  GDM_BUILD_EXAMPLES)
if (GDM_BUILD_EXAMPLES AND GDM_WINDOW_BACKEND STREQUAL "glfw" AND GDM_GL_LOADER STREQUAL "glad" AND GDM_USE_GLM)
  add_glutil_example(glutil_textureExample
        example/texture.cpp
  )

  add_glutil_example(glutil_modelExample
        example/model.cpp
  )

  add_glutil_example(glutil_manyCubesExample
        example/manyCubes.cpp
  )

  add_glutil_example(glutil_normalMappingExample
        example/normalMapping.cpp
  )

  add_glutil_example(glutil_debugLabelExample
        example/debugLabel.cpp
  )

  add_glutil_example(glutil_autoLabelingExample
        example/autoLabeling.cpp
  )

  add_glutil_example(glutil_stacktraceExample
        example/stacktrace.cpp
  )

  add_glutil_example(glutil_snapshotExample
        example/snapshot.cpp
  )

  add_glutil_example(glutil_trackerExample
        example/tracker.cpp
  )
endif()
