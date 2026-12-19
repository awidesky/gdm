cmake_minimum_required(VERSION 3.24)
project(GDM
	VERSION 1.1.0 
	LANGUAGES C CXX
	HOMEPAGE_URL "https://github.com/awidesky/gdm"
)
set(GDM_VERSION ${PROJECT_VERSION})

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Is gdm the main project, not a library?
string(COMPARE EQUAL "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}" GDM_STANDALONE)

# Build options
if (NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Default type of build is Debug.")
endif()

# GLUtil is an internal utility library: default ON only when GDM is the main project.
# Set this to ON manually when you need the library.
option(GDM_USE_GLUTIL "Enable GLUtil module" ${GDM_STANDALONE})
# Option to control GLUtil logging in non-debug builds
if (GDM_USE_GLUTIL)
    set(_gdm_glutil_disable_log_default OFF)
    if (NOT GDM_STANDALONE)
        set(_gdm_glutil_disable_log_default ON)
    endif()

    option(GLUTIL_DISABLE_LOG_ON_RELEASE "Disable GLUtil logging in non-debug builds"
        ${_gdm_glutil_disable_log_default}
    )

    unset(_gdm_glutil_disable_log_default)
else()
    unset(GLUTIL_DISABLE_LOG_ON_RELEASE CACHE)
endif()
option(GDM_BUILD_EXAMPLES "Build GDM/GLUtil examples" ${GDM_STANDALONE})
option(GDM_BUILD_TESTS "Build the GDM/GLUtil test programs" ${GDM_STANDALONE})
option(GDM_TLS_VERIFY "Enable TLS verification" ON)

# Variable for build config
set(_gdm_dbg "$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>")

if (GDM_BUILD_TESTS)
    enable_testing()
endif()

message(STATUS "[GDM] Version: ${PROJECT_VERSION}")

# Dependency providers
set(GDM_WINDOW_BACKEND "glfw" CACHE STRING
    "Window backend: none, glfw, or freeglut")
set_property(CACHE GDM_WINDOW_BACKEND
    PROPERTY STRINGS none glfw freeglut)

set(GDM_GL_LOADER "glad" CACHE STRING
    "OpenGL loader: none, glad, or glew glew-glad(glad wrapped by glew. gives glew interface but use glad internally for debug feature)")
set_property(CACHE GDM_GL_LOADER
    PROPERTY STRINGS none glad glew glew-glad)

option(GDM_USE_GLM "Enable GLM library" ON)

# Default external dependency directory; users may override via cache
set(GDM_EXTERNAL_DIR "${CMAKE_SOURCE_DIR}/external" CACHE PATH
    "Directory where GDM external dependencies are stored"
)
file(MAKE_DIRECTORY "${GDM_EXTERNAL_DIR}")
message(STATUS "[GDM] GDM_EXTERNAL_DIR: ${GDM_EXTERNAL_DIR}")

# For dependencies
include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON CACHE BOOL "")
if(DEFINED CMAKE_TLS_VERIFY)
    set(GDM_TLS_VERIFY ${CMAKE_TLS_VERIFY})
endif()
include(cmake/Dependencies.cmake)
include(cmake/FetchGlad.cmake)

# -----------------------
# User-configurable dependency versions
# -----------------------

# Create version/config cache variables only for selected dependencies
if (GDM_WINDOW_BACKEND STREQUAL "glfw")
    if(NOT DEFINED GDM_GLFW_VERSION)
        gdm_get_latest_version(
            REPO "glfw/glfw"
            TAG_RE "^([0-9]+\\.[0-9]+(\\.[0-9]+)?)$"
            OUT_VERSION GDM_GLFW_VERSION
        )
        set(GDM_GLFW_VERSION "${GDM_GLFW_VERSION}" CACHE STRING "GLFW version")
    endif()
    option(GDM_GLFW_STATIC "Use static GLFW when available" ON)
    find_package(Threads REQUIRED) # pre-find threads
elseif (GDM_WINDOW_BACKEND STREQUAL "freeglut")
    if(NOT DEFINED GDM_FREEGLUT_VERSION)
        gdm_get_latest_version(
            REPO "freeglut/freeglut"
            TAG_RE "^v?([0-9]+\\.[0-9]+(\\.[0-9]+)?)$"
            OUT_VERSION GDM_FREEGLUT_VERSION
        )
        set(GDM_FREEGLUT_VERSION "${GDM_FREEGLUT_VERSION}" CACHE STRING "FreeGLUT version")
    endif()
endif()

if (GDM_USE_GLM)
    if(NOT DEFINED GDM_GLM_VERSION)
        gdm_get_latest_version(
            REPO "g-truc/glm"
            TAG_RE "^([0-9]+\\.[0-9]+(\\.[0-9]+)?)$"
            OUT_VERSION GDM_GLM_VERSION
        )
        set(GDM_GLM_VERSION "${GDM_GLM_VERSION}" CACHE STRING "GLM version")
    endif()
endif()

if (GDM_GL_LOADER STREQUAL "glad")
    set(GDM_GLAD_API "4.6" CACHE STRING "GLAD GL API version (e.g. 4.6)")
    set(GDM_GLAD_PROFILE "core" CACHE STRING "GLAD GL profile")
    set_property(CACHE GDM_GLAD_PROFILE PROPERTY STRINGS core compatibility)

    set(_GDM_GLAD_EXTENSION_DEFAULT
        # The default extensions used by GLUtil - GL_KHR_debug for debug features, GL_EXT_texture_compression_s3tc for DDS loading
        "GL_KHR_debug;GL_EXT_texture_compression_s3tc"
    )

    if (NOT DEFINED GDM_GLAD_EXTENSION OR GDM_GLAD_EXTENSION STREQUAL "${_GDM_GLAD_EXTENSION_DEFAULT}")
        set(GDM_GLAD_EXTENSION "${_GDM_GLAD_EXTENSION_DEFAULT}" CACHE STRING
            "Additional GL extensions for glad (semicolon-separated list)" FORCE
        )
    endif()

    unset(_GDM_GLAD_EXTENSION_DEFAULT)

elseif (GDM_GL_LOADER STREQUAL "glew" OR GDM_GL_LOADER STREQUAL "glew-glad")
    # When GDM_GLEW_VERSION is specified to a version number, system-installed glew is
    # not searched; instead, Perlmint/glew-cmake is fetched, since system-installed 
    # glew's config packages carry no version file.
    # Anything else that is not "installed" (a commit, a branch or a full tag name) is
    # fetched from glew-cmake as that git ref (see _gdm_resolve_glew_cmake_version).
    # In the default value of GDM_GLEW_VERSION, "installed", first GDM searches for 
    # system-installed glew, and if found, use it no matter what version it is.
    # If not found, glew-cmake is fetched and used at its default commit
    # (_GDM_GLEW_DEFAULT_COMMIT below, for now instead of its newest tag).
    if (NOT DEFINED GDM_GLEW_VERSION)
        set(GDM_GLEW_VERSION "installed" CACHE STRING
            "GLEW version (or glew-cmake git ref) to build from source, or \"installed\" to prefer the system package when available")
        set_property(CACHE GDM_GLEW_VERSION PROPERTY STRINGS installed)
    else()
        set_property(CACHE GDM_GLEW_VERSION PROPERTY STRINGS installed)
    endif()

    option(GDM_GLEW_STATIC "Use static GLEW when available" ON)
endif()

# Clean up stale cache variables when provider selection changes
if (NOT GDM_WINDOW_BACKEND STREQUAL "glfw")
    unset(GDM_GLFW_VERSION CACHE)
    unset(GDM_GLFW_STATIC CACHE)
endif()

if (NOT GDM_WINDOW_BACKEND STREQUAL "freeglut")
    unset(GDM_FREEGLUT_VERSION CACHE)
endif()

if (NOT GDM_USE_GLM)
    unset(GDM_GLM_VERSION CACHE)
endif()

if (NOT GDM_GL_LOADER STREQUAL "glad")
    unset(GDM_GLAD_API CACHE)
    unset(GDM_GLAD_PROFILE CACHE)
    unset(GDM_GLAD_EXTENSION CACHE)
endif()

if (NOT (GDM_GL_LOADER STREQUAL "glew" OR GDM_GL_LOADER STREQUAL "glew-glad"))
    unset(GDM_GLEW_VERSION CACHE)
    unset(GDM_GLEW_STATIC CACHE)
endif()

# CMAKE_PREFIX_PATH append for Windows 
if(WIN32)
    set(_gdm_prefix_paths "")

    # helper macro
    macro(gdm_add_prefix_if_exists path)
        if(EXISTS "${path}")
            list(APPEND _gdm_prefix_paths "${path}")
        endif()
    endmacro()

    if(GDM_WINDOW_BACKEND STREQUAL "glfw")
        gdm_add_prefix_if_exists("C:/Program Files/GLFW")
        gdm_add_prefix_if_exists("C:/Program Files (x86)/GLFW")
    elseif(GDM_WINDOW_BACKEND STREQUAL "freeglut")
        gdm_add_prefix_if_exists("C:/Program Files/freeglut")
        gdm_add_prefix_if_exists("C:/Program Files (x86)/freeglut")
    endif()
    
    if(GDM_USE_GLM)
        gdm_add_prefix_if_exists("C:/Program Files/glm")
        gdm_add_prefix_if_exists("C:/Program Files (x86)/glm")
    endif()
    
    if(GDM_GL_LOADER STREQUAL "glew" OR GDM_GL_LOADER STREQUAL "glew-glad")
        gdm_add_prefix_if_exists("C:/Program Files/GLEW")
        gdm_add_prefix_if_exists("C:/Program Files (x86)/GLEW")
    endif()

    # apply
    if(_gdm_prefix_paths)
        list(REMOVE_DUPLICATES _gdm_prefix_paths)
        string(JOIN ";" _gdm_prefix_string ${_gdm_prefix_paths})

        if(DEFINED CMAKE_PREFIX_PATH)
            set(CMAKE_PREFIX_PATH
                "${CMAKE_PREFIX_PATH};${_gdm_prefix_string}"
                CACHE PATH "Prefix path" FORCE
            )
        else()
            set(CMAKE_PREFIX_PATH
                "${_gdm_prefix_string}"
                CACHE PATH "Prefix path" FORCE
            )
        endif()
    endif()
endif()

# -----------------------
# OpenGL (system)
# -----------------------
find_package(OpenGL REQUIRED)
add_library(gdm_opengl INTERFACE)
add_library(gdm::opengl ALIAS gdm_opengl)
if(TARGET OpenGL::GL)
    target_link_libraries(gdm_opengl INTERFACE OpenGL::GL)
elseif(TARGET OpenGL::OpenGL)
    target_link_libraries(gdm_opengl INTERFACE OpenGL::OpenGL)
else()
    message(FATAL_ERROR "[GDM] No usable OpenGL target found!")
endif()

foreach(target
    OpenGL::GL OpenGL::GLU OpenGL::OpenGL OpenGL::GLX OpenGL::EGL OpenGL::GLES2 OpenGL::GLES3)
    if(TARGET ${target})
        set_property(TARGET ${target} PROPERTY IMPORTED_GLOBAL TRUE)
    endif()
endforeach()
set(_gdm_defs GDM_HAS_OPENGL)

# measure start time for dependency fetching and generation
string(TIMESTAMP START_TIME "%s" UTC)

# -----------------------
# Window backend (GLFW, FreeGLUT)
# -----------------------
if (GDM_WINDOW_BACKEND STREQUAL "none")
    add_library(gdm_window INTERFACE)
    add_library(gdm::window ALIAS gdm_window)
    list(APPEND _gdm_defs GDM_HAS_WINDOW_NONE)
elseif (GDM_WINDOW_BACKEND STREQUAL "glfw")
    # Derive git tag from version (strip trailing .0)
    set(GDM_GLFW_GIT_TAG ${GDM_GLFW_VERSION})
    string(REGEX REPLACE "\\.0$" "" GDM_GLFW_GIT_TAG "${GDM_GLFW_GIT_TAG}")

    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    if (GDM_GLFW_STATIC)
        set(GLFW_LIBRARY_TYPE STATIC CACHE STRING "" FORCE)
    else()
        set(GLFW_LIBRARY_TYPE SHARED CACHE STRING "" FORCE)
    endif()

    gdm_use_or_fetch_package(
        NAME glfw3
        VERSION ${GDM_GLFW_VERSION}
        GIT_REPOSITORY https://github.com/glfw/glfw
        GIT_TAG ${GDM_GLFW_GIT_TAG}
        ALIAS_TARGET gdm::window
        CANDIDATE_TARGETS glfw glfw3 glfw::glfw
    )

    if (MSVC)
        foreach(t glfw glfw3)
            if(TARGET ${t})
                get_target_property(_is_imported ${t} IMPORTED)

                if (NOT _is_imported)
                    target_compile_options(${t} PRIVATE "/utf-8")
                endif()
            endif()
        endforeach()
    endif()
    list(APPEND _gdm_defs GDM_HAS_GLFW)
elseif (GDM_WINDOW_BACKEND STREQUAL "freeglut")
    set(GDM_FREEGLUT_GIT_TAG "v${GDM_FREEGLUT_VERSION}")

    set(FREEGLUT_BUILD_DEMOS OFF CACHE BOOL "" FORCE)

    # freeglut's UNIX default backend is X11, and macOS ships no GLX headers
    # (its OpenGL is OpenGL.framework), and the native Cocoa backend is used.
    # That backend only exists from 3.8 on; a user who wants X11
    # on a Mac after all can still ask for it with -DFREEGLUT_COCOA=OFF.
    if(APPLE AND GDM_FREEGLUT_VERSION VERSION_GREATER_EQUAL 3.8 AND NOT DEFINED FREEGLUT_COCOA)
        set(FREEGLUT_COCOA ON CACHE BOOL "Use freeglut's native Cocoa backend (macOS)")
    endif()

    set(_gdm_freeglut_targets
        freeglut freeglut_static freeglut::freeglut freeglut::freeglut_static)

    gdm_use_or_fetch_package(
        NAME freeglut
        VERSION ${GDM_FREEGLUT_VERSION}
        GIT_REPOSITORY https://github.com/freeglut/freeglut
        GIT_TAG ${GDM_FREEGLUT_GIT_TAG}
        ALIAS_TARGET gdm::window
        CANDIDATE_TARGETS ${_gdm_freeglut_targets}
    )

    # freeglut declares no target_include_directories(); it only uses the legacy
    # directory-scope INCLUDE_DIRECTORIES(), which never reaches to the consumer.
    # So a freeglut built from the sources offers no path to GL/freeglut.h
    # A package found by find_package does carry its own include directory.
    foreach(_gdm_fg_target IN LISTS _gdm_freeglut_targets)
        if(TARGET ${_gdm_fg_target})
            get_target_property(_gdm_fg_includes ${_gdm_fg_target} INTERFACE_INCLUDE_DIRECTORIES)
            if(NOT _gdm_fg_includes)
                set(_gdm_fg_include_dir
                    "${GDM_EXTERNAL_DIR}/freeglut-${GDM_FREEGLUT_VERSION}/include")
                if(EXISTS "${_gdm_fg_include_dir}")
                    # BUILD_INTERFACE, because freeglut's targets are exported (install(EXPORT ...))
                    # and CMake refuses a source-tree path in an exported interface.
                    # The generator expression marks the path as build-tree-only
                    target_include_directories(${_gdm_fg_target} INTERFACE
                        "$<BUILD_INTERFACE:${_gdm_fg_include_dir}>")
                    message(STATUS
                        "[${PROJECT_NAME}] ${_gdm_fg_target} exposes no include "
                        "directory (freeglut's own CMake sets none); adding ${_gdm_fg_include_dir}"
                    )
                endif()
                unset(_gdm_fg_include_dir)
            endif()
            unset(_gdm_fg_includes)
        endif()
    endforeach()
    unset(_gdm_freeglut_targets)
    list(APPEND _gdm_defs GDM_HAS_FREEGLUT)
else()
    message(FATAL_ERROR "[GDM] Unsupported GDM_WINDOW_BACKEND: ${GDM_WINDOW_BACKEND}")
endif()

# -----------------------
# OpenGL loader (GLAD, GLEW)
# -----------------------

# glew-cmake's default is a commit, not newest tag. The newest tag, glew-cmake-2.3.1,
# skips AGL on Darwin 25+ (macOS 26) by falling into its non-Apple branch, which does
# find_package(X11 REQUIRED): configure fails on a Mac without X11, and links X11 where
# one is found (e.g. Homebrew's libX11). 9d88905 (USE_AGL option, default OFF -
# https://github.com/Perlmint/glew-cmake/pull/85) fixes it, but no tag contains it yet.
# A version set in GDM_GLEW_VERSION is still fetched by its tag, as asked.
# TODO_later: once a glew-cmake tag contains 9d88905, return glew to the way GLFW and GLM
# are resolved, as the code before 6c86a77 did (git show 6c86a77^:CMakeLists.txt):
# "installed" with no usable system GLEW resolves the newest tag (gdm_get_latest_version,
# REPO "Perlmint/glew-cmake", TAG_RE "^glew-cmake-([0-9]+\\.[0-9]+(\\.[0-9]+)?)$") into
# the GDM_GLEW_VERSION cache entry, GIT_TAG is always glew-cmake-${GDM_GLEW_VERSION}, and
# both VERSION arguments and _gdm_real_glew_root use GDM_GLEW_VERSION again.
# Drop this pin with _gdm_resolve_glew_cmake_version, _GDM_GLEW_DIR_VERSION, the git ref
# input, and their text in README (Dependency Resolution, GDM_GLEW_VERSION).
set(_GDM_GLEW_DEFAULT_COMMIT 9d8890503438f6f4fad68d8ae9543b9fc177c80a)

# Sets GDM_GLEW_GIT_TAG (what is fetched) and _GDM_GLEW_DIR_VERSION (the <ver> of
# external/glew-cmake-<ver>) from GDM_GLEW_VERSION:
#  - a version is its tag: 2.3.1 is glew-cmake-2.3.1. It needs a dot (every glew-cmake
#    tag has one), so an all-digit short commit hash is still a ref, while any version
#    is in the form find_package accepts (checked in gdm_use_or_fetch_package)
#  - "installed" (no usable system GLEW was found) is the default commit above
#  - anything else is a git ref as given: a commit, a branch or a full tag name.
#    A branch is fetched once; delete its external/ directory to fetch it again.
# The cache entry is never rewritten, so "installed" keeps preferring the system GLEW
# and follows the default commit when it moves.
macro(_gdm_resolve_glew_cmake_version)
    if (GDM_GLEW_VERSION MATCHES "^[0-9]+(\\.[0-9]+)+$")
        set(GDM_GLEW_GIT_TAG "glew-cmake-${GDM_GLEW_VERSION}")
        set(_GDM_GLEW_DIR_VERSION "${GDM_GLEW_VERSION}")
    else()
        if (GDM_GLEW_VERSION STREQUAL "installed")
            set(GDM_GLEW_GIT_TAG "${_GDM_GLEW_DEFAULT_COMMIT}")
        else()
            set(GDM_GLEW_GIT_TAG "${GDM_GLEW_VERSION}")
        endif()
        # A full commit hash is shortened as gdm_fetch_files does, and a branch's '/'
        # would nest the directory (MATCHES has no {n}, so the length is checked apart)
        string(LENGTH "${GDM_GLEW_GIT_TAG}" _gdm_glew_ref_len)
        if (_gdm_glew_ref_len EQUAL 40 AND GDM_GLEW_GIT_TAG MATCHES "^[0-9a-fA-F]+$")
            string(SUBSTRING "${GDM_GLEW_GIT_TAG}" 0 7 _GDM_GLEW_DIR_VERSION)
        else()
            string(REGEX REPLACE "[^A-Za-z0-9._-]" "-" _GDM_GLEW_DIR_VERSION "${GDM_GLEW_GIT_TAG}")
        endif()
        unset(_gdm_glew_ref_len)
    endif()
endmacro()

# glew-cmake 2.3.0, and 2.3.1 below macOS 26, find AGL as REQUIRED, which newer SDKs
# no longer ship; an empty cache entry satisfies that and links nothing. Only a
# GDM_GLEW_VERSION set by the user needs this: the default commit links no AGL.
if (APPLE AND (GDM_GL_LOADER STREQUAL "glew" OR GDM_GL_LOADER STREQUAL "glew-glad"))
    set(AGL_LIBRARY "" CACHE FILEPATH
        "AGL is deprecated and unused; skipped to work around glew-cmake linking it (issue #84)" FORCE)
endif()

if (GDM_GL_LOADER STREQUAL "none")
    add_library(gdm_loader INTERFACE)
    add_library(gdm::loader ALIAS gdm_loader)
    list(APPEND _gdm_defs GDM_HAS_LOADER_NONE)
elseif (GDM_GL_LOADER STREQUAL "glad")
    gdm_fetch_glad(
        OUT_VAR _glad_debug_dir
        BASE_DIR ${GDM_EXTERNAL_DIR}
        LANG "gl"
        APIS "${GDM_GLAD_API}"
        PROFILES "${GDM_GLAD_PROFILE}"
        OPTIONS DEBUG
        EXTENSIONS ${GDM_GLAD_EXTENSION}
    )

    gdm_fetch_glad(
        OUT_VAR _glad_release_dir
        BASE_DIR ${GDM_EXTERNAL_DIR}
        LANG "gl"
        APIS "${GDM_GLAD_API}"
        PROFILES "${GDM_GLAD_PROFILE}"
        EXTENSIONS ${GDM_GLAD_EXTENSION}
    )

    add_library(gdm_glad_debug STATIC
        "${_glad_debug_dir}/src/gl.c"
    )
    target_include_directories(gdm_glad_debug PUBLIC
        "${_glad_debug_dir}/include"
    )

    add_library(gdm_glad_release STATIC
        "${_glad_release_dir}/src/gl.c"
    )
    target_include_directories(gdm_glad_release PUBLIC
        "${_glad_release_dir}/include"
    )

    add_library(gdm_loader INTERFACE)
    add_library(gdm::loader ALIAS gdm_loader)
    add_dependencies(gdm_loader gdm_glad_debug gdm_glad_release)
    target_link_libraries(gdm_loader INTERFACE
        $<${_gdm_dbg}:gdm_glad_debug>
        $<$<NOT:${_gdm_dbg}>:gdm_glad_release>
    )
    list(APPEND _gdm_defs GDM_HAS_GLAD)

elseif (GDM_GL_LOADER STREQUAL "glew")
    if (GDM_WINDOW_BACKEND STREQUAL "none")
        message(FATAL_ERROR "[GDM] GDM_GL_LOADER=glew requires GDM_WINDOW_BACKEND=glfw or freeglut.")
    endif()

    # A concrete version means "use exactly this version of glew", so glew-cmake is used,
    # since it's hard to find specific version of installed glew.
    # "installed" means "prefer the system package, and fall back to glew-cmake at its default commit"
    # Note that some system packages provides only static or shared version of glew
    # (Homebrew, Ubuntu, vcpkg: shared only). GDM_GLEW_STATIC picks the variant when
    # the package has both, and otherwise the one it has is used.
    # To be sure of a static GLEW, set a version: glew-cmake is then always built,
    # with the GDM_GLEW_STATIC linkage.
    set(_gdm_glew_target "")
    if (GDM_GLEW_VERSION STREQUAL "installed")
        find_package(GLEW QUIET)

        if (TARGET GLEW::GLEW)
            if (GDM_GLEW_STATIC AND TARGET GLEW::glew_s)
                set(_gdm_glew_target GLEW::glew_s)
            elseif (NOT GDM_GLEW_STATIC AND TARGET GLEW::glew)
                set(_gdm_glew_target GLEW::glew)
            elseif (NOT GDM_GLEW_STATIC AND TARGET GLEW::GLEW)
                set(_gdm_glew_target GLEW::GLEW)
            else()
                # The package lacks the GDM_GLEW_STATIC variant: use the one it has
                if (TARGET GLEW::glew)
                    set(_gdm_glew_target GLEW::glew)
                elseif (TARGET GLEW::glew_s)
                    set(_gdm_glew_target GLEW::glew_s)
                else()
                    set(_gdm_glew_target GLEW::GLEW)
                endif()
                message(STATUS
                    "[GDM] GDM_GLEW_STATIC is ${GDM_GLEW_STATIC}, which the installed GLEW does not provide. Using its ${_gdm_glew_target}.")
            endif()
        endif()
    endif()

    # Whatever was chosen (an installed target, or the alias for the freshly built one)
    # is what the gdm::loader links.
    if (_gdm_glew_target)
        # A GLEW config package carries no version file, so find_package cannot
        # answer "which version" the way it does for glfw3 or glm. 
        gdm_installed_glew_version(TARGET ${_gdm_glew_target})
    else()
        if (GDM_GLEW_VERSION STREQUAL "installed")
            message(STATUS "[GDM] No system GLEW found. Falling back to glew-cmake.")
        endif()

        _gdm_resolve_glew_cmake_version()

        # Configure glew-cmake to build only libs (no glewinfo/visualinfo)
        set(ONLY_LIBS ON CACHE BOOL "" FORCE)

        if (GDM_GLEW_STATIC)
            set(glew-cmake_BUILD_SHARED OFF CACHE BOOL "" FORCE)
            set(glew-cmake_BUILD_STATIC ON CACHE BOOL "" FORCE)
        else()
            set(glew-cmake_BUILD_SHARED ON CACHE BOOL "" FORCE)
            set(glew-cmake_BUILD_STATIC OFF CACHE BOOL "" FORCE)
        endif()

        # Link through a private alias, so it cannot collide with a GLEW::GLEW target
        # that anything else (the user's project, another dependency) may have created.
        gdm_use_or_fetch_package(
            NAME glew-cmake
            VERSION ${_GDM_GLEW_DIR_VERSION}
            GIT_REPOSITORY https://github.com/Perlmint/glew-cmake
            GIT_TAG ${GDM_GLEW_GIT_TAG}
            ALIAS_TARGET gdm::glew
            CANDIDATE_TARGETS libglew_static libglew_shared
        )

        set(_gdm_glew_target gdm::glew)
    endif()

    add_library(gdm_loader INTERFACE)
    add_library(gdm::loader ALIAS gdm_loader)
    target_link_libraries(gdm_loader INTERFACE ${_gdm_glew_target})
    list(APPEND _gdm_defs GDM_HAS_GLEW)
    unset(_gdm_glew_target)
    unset(GDM_GLEW_GIT_TAG)
    unset(_GDM_GLEW_DIR_VERSION)

elseif (GDM_GL_LOADER STREQUAL "glew-glad")
    gdm_fetch_glad_allEXT(
        OUT_VAR _glad_allex_debug_dir
        BASE_DIR ${GDM_EXTERNAL_DIR}
        GLAD_OPTIONS DEBUG
    )

    gdm_fetch_glad_allEXT(
        OUT_VAR _glad_allex_release_dir
        BASE_DIR ${GDM_EXTERNAL_DIR}
    )

    add_library(gdm_glad_allext_debug STATIC
        "${_glad_allex_debug_dir}/src/gl.c"
    )
    target_include_directories(gdm_glad_allext_debug PUBLIC
        "${_glad_allex_debug_dir}/include"
    )

    add_library(gdm_glad_allext_release STATIC
        "${_glad_allex_release_dir}/src/gl.c"
    )
    target_include_directories(gdm_glad_allext_release PUBLIC
        "${_glad_allex_release_dir}/include"
    )

    # GLEW is always built from source for glew-glad: the generated GL/glew.h
    # shim is a rewrite of glew-cmake's own header, so the sources have to be
    # there. "installed" still resolves the default commit, as a fallback would.
    _gdm_resolve_glew_cmake_version()

    # Configure glew-cmake to build only libs (no glewinfo/visualinfo)
    set(ONLY_LIBS ON CACHE BOOL "" FORCE)

    if (GDM_GLEW_STATIC)
        set(glew-cmake_BUILD_SHARED OFF CACHE BOOL "" FORCE)
        set(glew-cmake_BUILD_STATIC ON CACHE BOOL "" FORCE)
        set(_gdm_glewglad_glew_target libglew_static)
    else()
        set(glew-cmake_BUILD_SHARED ON CACHE BOOL "" FORCE)
        set(glew-cmake_BUILD_STATIC OFF CACHE BOOL "" FORCE)
        set(_gdm_glewglad_glew_target libglew_shared)
    endif()

    gdm_use_or_fetch_package(
        NAME glew-cmake
        VERSION ${_GDM_GLEW_DIR_VERSION}
        GIT_REPOSITORY https://github.com/Perlmint/glew-cmake
        GIT_TAG ${GDM_GLEW_GIT_TAG}
        CANDIDATE_TARGETS ${_gdm_glewglad_glew_target}
    )
    if (NOT TARGET ${_gdm_glewglad_glew_target})
        message(FATAL_ERROR
            "[GDM] Failed to resolve glew-cmake target '${_gdm_glewglad_glew_target}' for glew-glad.")
    endif()


    # Find the directory that contains GL/glew.h
    set(_gdm_real_glew_root "${GDM_EXTERNAL_DIR}/glew-cmake-${_GDM_GLEW_DIR_VERSION}/include")
    if (NOT _gdm_real_glew_root)
        message(FATAL_ERROR "[GDM] Could not locate real GL/glew.h in ${_gdm_real_glew_root}")
    endif()

    # Generate glew-glad wrapper header (fake glew.h)
    set(_gdm_real_glew_h "${_gdm_real_glew_root}/GL/glew.h")

    set(_gdm_glewglad_gen_root "${CMAKE_BINARY_DIR}/_gdm_deps/glew_glad")
    set(_gdm_glewglad_gen_inc  "${_gdm_glewglad_gen_root}/include")
    set(_gdm_fake_glew_h "${_gdm_glewglad_gen_inc}/GL/glew.h")

    # Skip header generation if it already exists
    if (NOT EXISTS "${_gdm_fake_glew_h}")
        file(MAKE_DIRECTORY "${_gdm_glewglad_gen_inc}/GL")
        file(STRINGS "${_gdm_real_glew_h}" _gdm_glew_h_lines)
        message(DEBUG "glew-glad header generation dir : ${_gdm_glewglad_gen_inc}")

        set(_gdm_strip_define_count 0)
        set(_gdm_strip_typedef_count 0)
        set(_gdm_strip_export_count 0)

        set(_gdm_fake_glew_h_text [=[/* Auto-generated by GDM: GLEW interface, but gl function loading by GLAD */
#ifndef GDM_GLEW_GLAD_GLEW_H
#define GDM_GLEW_GLAD_GLEW_H
]=])
        foreach(line IN LISTS _gdm_glew_h_lines)
            # Strip: #define glXxx GLEW_GET_FUN(...)
            if(line MATCHES "^[ \t]*#[ \t]*define[ \t]+gl[A-Za-z0-9_]+[ \t]+GLEW_GET_FUN[ \t]*[(]")
                math(EXPR _gdm_strip_define_count "${_gdm_strip_define_count} + 1")
                continue()
            endif()
            # Strip: typedef ... PFNGLXXXPROC ... (opening line of typedef, may be multi-line)
            if(line MATCHES "^[ \t]*typedef[ \t]+[^;]*[(]GLAPIENTRY[ \t]*[*][ \t]*PFNGL[A-Z0-9_]+PROC[)][ \t]*[(]")
                math(EXPR _gdm_strip_typedef_count "${_gdm_strip_typedef_count} + 1")
                continue()
            endif()
            # Strip: GLEW_FUN_EXPORT PFNGLXXXPROC __glewXxx;
            if(line MATCHES "^[ \t]*GLEW_FUN_EXPORT[ \t]+PFNGL[A-Z0-9_]+[ \t]+__glew[A-Za-z0-9_]+[ \t]*;")
                math(EXPR _gdm_strip_export_count "${_gdm_strip_export_count} + 1")
                continue()
            endif()

            # Strip: GLhandleARB must be void * in apple, unsigned int in else.
            # but glew.h does not do that.
            if(line MATCHES "^[ \t]*typedef[ \t]+unsigned[ \t]+int[ \t]+GLhandleARB[ \t]*;")
                continue()
            endif()

            string(APPEND _gdm_fake_glew_h_text "${line}\n")
        endforeach()
        string(APPEND _gdm_fake_glew_h_text [=[

// if not undef, glew.h will complain that another gl header is included.
#undef __gl_h_
#undef __glext_h_
// glad define some values like 0x000A, and glew does 0xA. so, undef or we get a warning
#if defined(_MSC_VER)
	#pragma warning(push)
	#pragma warning(disable : 4005)
	#include <glad/gl.h>
	#pragma warning(pop)
#elif defined(__clang__)
	#pragma clang diagnostic push
	#pragma clang diagnostic ignored "-Wmacro-redefined"
	#include <glad/gl.h>
	#pragma clang diagnostic pop
#elif defined(__GNUC__)
	#pragma GCC system_header
	#include <glad/gl.h>
#else
	#include <glad/gl.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif
GLEWAPI GLenum GLEWAPIENTRY gdm_glew_glad_glewInit(void);
#ifdef __cplusplus
}
#endif
#define glewInit gdm_glew_glad_glewInit
#endif //GDM_GLEW_GLAD_GLEW_H
]=])
        file(WRITE "${_gdm_fake_glew_h}" "${_gdm_fake_glew_h_text}")
        unset(_gdm_fake_glew_h_text)
        unset(_gdm_glew_h_lines)
        message(STATUS
            "[GDM] glew-glad wrapper: "
            "removed ${_gdm_strip_define_count} gl* functions, "
            "${_gdm_strip_typedef_count} PFNGL typedefs, "
            "${_gdm_strip_export_count} GLEW_FUN_EXPORT declarations"
        )
    else()
        message(DEBUG "glew-glad wrapper header already exists, skipping generation")
    endif()

    # add glew wrapper front target
    add_library(gdm_glew_glad STATIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/glewToGlad.cpp
    )

    target_include_directories(gdm_glew_glad
        PUBLIC ${_gdm_glewglad_gen_inc}
    )

    add_library(gdm_glewglad_glad INTERFACE)
    # glutil links gdm_glewglad_glad instead of gdm::gdm, so it needs <GL/glew.h> from it.
    target_include_directories(gdm_glewglad_glad INTERFACE
        $<BUILD_INTERFACE:${_gdm_glewglad_gen_inc}>
    )
    add_dependencies(gdm_glewglad_glad gdm_glad_allext_debug gdm_glad_allext_release)
    target_link_libraries(gdm_glewglad_glad INTERFACE
        $<${_gdm_dbg}:gdm_glad_allext_debug>
        $<$<NOT:${_gdm_dbg}>:gdm_glad_allext_release>
    )
    unset(_gdm_real_glew_root)
    unset(_gdm_glewglad_gen_inc)
    unset(_gdm_glewglad_gen_root)
    # linke gdm::defs so that glew-glad know if GDM_DEBUG and GDM_HAS_GLUTIL is defined.
    target_link_libraries(gdm_glew_glad
        PUBLIC
            gdm_glewglad_glad
        PRIVATE
            gdm::defs
            gdm::window
            ${_gdm_glewglad_glew_target}
    )

    # GLEW's headers declare every entry point __declspec(dllimport)
    # on Windows unless GLEW_STATIC is defined.
    # The static GLEW is linked privately, so the definition on its target
    # does not reach the code that includes the header (the example, glutil)
    # They would look for the DLL's import symbols and fail to link with
    # a pile of unresolved __imp_* externals.
    if (GDM_GLEW_STATIC)
        target_compile_definitions(gdm_glew_glad PUBLIC GLEW_STATIC)
        target_compile_definitions(gdm_glewglad_glad INTERFACE GLEW_STATIC)
    endif()

    add_library(gdm_loader INTERFACE)
    add_library(gdm::loader ALIAS gdm_loader)
    target_link_libraries(gdm_loader INTERFACE gdm_glew_glad)

    list(APPEND _gdm_defs GDM_HAS_GLEW)
    list(APPEND _gdm_defs GDM_HAS_GLAD)
    list(APPEND _gdm_defs GDM_HAS_GLEW_GLAD)

    set_target_properties(gdm_glad_allext_debug   PROPERTIES FOLDER "GLEW_GLAD")
    set_target_properties(gdm_glad_allext_release PROPERTIES FOLDER "GLEW_GLAD")
    set_target_properties(${_gdm_glewglad_glew_target} PROPERTIES FOLDER "GLEW_GLAD")
    set_target_properties(gdm_glew_glad           PROPERTIES FOLDER "GLEW_GLAD")
    unset(_gdm_glewglad_glew_target)
    unset(GDM_GLEW_GIT_TAG)
    unset(_GDM_GLEW_DIR_VERSION)

else()
    message(FATAL_ERROR "[GDM] Unsupported GDM_GL_LOADER: ${GDM_GL_LOADER}")
endif()

if (TARGET gdm_glad_debug)
    set_target_properties(gdm_glad_debug PROPERTIES FOLDER "GLAD")
endif()
if (TARGET gdm_glad_release)
    set_target_properties(gdm_glad_release PROPERTIES FOLDER "GLAD")
endif()
if (TARGET gdm_glad_single)
    set_target_properties(gdm_glad_single PROPERTIES FOLDER "GLAD")
endif()


# -----------------------
# GLM
# -----------------------
if (GDM_USE_GLM)
    set(GLM_ENABLE_CXX_17 ON)
    gdm_use_or_fetch_package(
        NAME glm
        VERSION ${GDM_GLM_VERSION}
        GIT_REPOSITORY https://github.com/g-truc/glm
        GIT_TAG ${GDM_GLM_VERSION}
        CANDIDATE_TARGETS glm::glm
    )

    add_library(gdm_math INTERFACE)
    add_library(gdm::math ALIAS gdm_math)
    target_link_libraries(gdm_math INTERFACE glm::glm)
    list(APPEND _gdm_defs GDM_HAS_GLM)
else()
    add_library(gdm_math INTERFACE)
    add_library(gdm::math ALIAS gdm_math)
endif()

# measure end time for dependency fetching and generation
string(TIMESTAMP END_TIME "%s" UTC)
math(EXPR ELAPSED_TIME "${END_TIME} - ${START_TIME}")
message(STATUS "[GDM] Resolving dependencies took ${ELAPSED_TIME} seconds")

# -----------------------
# GLUtil (internal, optional)
# -----------------------
if (GDM_USE_GLUTIL)
    add_subdirectory(external/glutil)
    target_link_libraries(glutil PUBLIC gdm_defs)
    list(APPEND _gdm_defs GDM_HAS_GLUTIL)

    target_compile_definitions(glutil PUBLIC
        GLUTIL_DISABLE_LOG_ON_RELEASE=$<BOOL:${GLUTIL_DISABLE_LOG_ON_RELEASE}>
    )
    add_library(gdm_glutil INTERFACE)
    add_library(gdm::glutil ALIAS gdm_glutil)
    target_link_libraries(gdm_glutil INTERFACE glutil)
endif()

# compile-time definitions
add_library(gdm_defs INTERFACE)
add_library(gdm::defs ALIAS gdm_defs)

target_compile_definitions(gdm_defs INTERFACE
    ${_gdm_defs}

    $<${_gdm_dbg}:GDM_DEBUG=1>
    $<$<NOT:${_gdm_dbg}>:GDM_DEBUG=0>

    # Build type as macro
    $<$<CONFIG:Debug>:GDM_BUILD_TYPE_DEBUG>
    $<$<CONFIG:Release>:GDM_BUILD_TYPE_RELEASE>
    $<$<CONFIG:RelWithDebInfo>:GDM_BUILD_TYPE_RELWITHDEBINFO>
    $<$<CONFIG:MinSizeRel>:GDM_BUILD_TYPE_MINSIZEREL>
)

# -----------------------
# deps
# -----------------------
add_library(gdm_deps INTERFACE)
add_library(gdm::deps ALIAS gdm_deps)

target_link_libraries(gdm_deps
    INTERFACE
        gdm::defs
        gdm::opengl
        gdm::window
        gdm::loader
        gdm::math
)

if (GDM_GL_LOADER STREQUAL "glew-glad")
    target_compile_definitions(gdm_glew_glad PRIVATE ${_gdm_defs})
endif()
unset(_gdm_defs)

# -----------------------
# meta target (for user)
# -----------------------
add_library(gdm INTERFACE)
add_library(gdm::gdm ALIAS gdm)

target_link_libraries(gdm
    INTERFACE
        gdm::deps
)

if (GDM_USE_GLUTIL AND TARGET glutil)
    target_link_libraries(gdm INTERFACE glutil)
endif()

if (GDM_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
