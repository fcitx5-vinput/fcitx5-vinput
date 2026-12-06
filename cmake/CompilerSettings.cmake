# cmake/CompilerSettings.cmake Project-wide compiler behavior, diagnostic warnings, C++20 standard
# enforcement, symbol visibility, and link-time optimization (LTO/IPO).
#
# Toolchain preferences (such as compiler selection, mold linker, or sccache/ccache) belong to
# CMakePresets.json and the build environment, keeping project rules decoupled.

# 1. C++ standard enforcement
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (POLICY CMP0063)
  cmake_policy(SET CMP0063 NEW)
endif ()

if (POLICY CMP0067)
  cmake_policy(SET CMP0067 NEW)
endif ()

# 1. Symbol visibility and dead-code stripping
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

add_compile_options(-ffunction-sections -fdata-sections)
add_link_options(-Wl,--gc-sections -Wl,--as-needed)

if (NOT APPLE AND NOT EMSCRIPTEN)
  set(CMAKE_SHARED_LINKER_FLAGS "-Wl,--no-undefined -Wl,--as-needed ${CMAKE_SHARED_LINKER_FLAGS}")
  set(CMAKE_MODULE_LINKER_FLAGS "-Wl,--no-undefined -Wl,--as-needed ${CMAKE_MODULE_LINKER_FLAGS}")
endif ()

# 1. RPATH for non-system library install directories (e.g. Nix store prefixes)
list(FIND CMAKE_PLATFORM_IMPLICIT_LINK_DIRECTORIES "${CMAKE_INSTALL_FULL_LIBDIR}"
     _vinput_is_system_platform_libdir
)
list(FIND CMAKE_CXX_IMPLICIT_LINK_DIRECTORIES "${CMAKE_INSTALL_FULL_LIBDIR}"
     _vinput_is_system_cxx_libdir
)
if ("${_vinput_is_system_platform_libdir}" STREQUAL "-1" AND "${_vinput_is_system_cxx_libdir}"
                                                            STREQUAL "-1"
)
  set(CMAKE_SKIP_BUILD_RPATH FALSE)
  set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
  set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_FULL_LIBDIR}")
  set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
endif ()
unset(_vinput_is_system_platform_libdir)
unset(_vinput_is_system_cxx_libdir)

# 1. Interprocedural Optimization (IPO / LTO)
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
if (ipo_supported)
  if (NOT DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION AND NOT DEFINED
                                                         CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE
  )
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
  endif ()
  if (NOT DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION
      AND NOT DEFINED CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO
  )
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
  endif ()
  message(STATUS "Interprocedural Optimization (LTO) enabled for Release builds")
else ()
  message(STATUS "Interprocedural Optimization (LTO) not supported: ${ipo_error}")
endif ()

# 1. Compiler warnings and diagnostic flags
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(
    -Wall
    -Wextra
    -Wunused
    -Wunneeded-internal-declaration
    -Wunneeded-member-function
    -Wunreachable-code
    -Wredundant-decls
  )
elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
  add_compile_options(-Wall -Wextra -Wunused -Wredundant-decls)
endif ()

if (VINPUT_ENABLE_WERROR)
  add_compile_options(-Werror)
endif ()
