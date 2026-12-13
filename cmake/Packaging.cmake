# cmake/Packaging.cmake CPack configuration for self-contained per-frontend DEB/RPM packages.

set(VINPUT_PACKAGE_RELEASE
    "1"
    CACHE STRING "Package release revision for distro packages"
)
set(VINPUT_PACKAGE_CONTACT
    "Vinput maintainers <noreply@github.com>"
    CACHE STRING "Contact metadata used by generated distro packages"
)
set(VINPUT_PACKAGE_HOMEPAGE_URL
    "https://github.com/vinput-universe/vinput"
    CACHE STRING "Homepage URL used by generated distro packages"
)
set(VINPUT_PACKAGE_FRONTEND
    "auto"
    CACHE STRING "Frontend bundled into CPack package: auto, fcitx5, fcitx4, ibus, or core"
)
set_property(CACHE VINPUT_PACKAGE_FRONTEND PROPERTY STRINGS auto fcitx5 fcitx4 ibus core)

set(_vinput_pkg_frontend "${VINPUT_PACKAGE_FRONTEND}")
if (_vinput_pkg_frontend STREQUAL "auto")
  if (VINPUT_BUILD_FCITX5_ADDON)
    set(_vinput_pkg_frontend "fcitx5")
  elseif (VINPUT_BUILD_FCITX4_ADDON)
    set(_vinput_pkg_frontend "fcitx4")
  elseif (VINPUT_BUILD_IBUS_FRONTEND)
    set(_vinput_pkg_frontend "ibus")
  else ()
    set(_vinput_pkg_frontend "core")
  endif ()
endif ()

if (_vinput_pkg_frontend STREQUAL "fcitx5")
  set(_vinput_pkg_base "fcitx5-vinput")
  set(_vinput_pkg_summary "Voice input for Fcitx5 with local/cloud ASR and LLM post-processing")
  set(_vinput_deb_frontend_dep "fcitx5 (>= 5.0.5)")
  set(_vinput_rpm_frontend_dep "fcitx5 >= 5.0.5")
elseif (_vinput_pkg_frontend STREQUAL "fcitx4")
  set(_vinput_pkg_base "fcitx4-vinput")
  set(_vinput_pkg_summary "Voice input for Fcitx4 with local/cloud ASR and LLM post-processing")
  set(_vinput_deb_frontend_dep "fcitx")
  set(_vinput_rpm_frontend_dep "fcitx")
elseif (_vinput_pkg_frontend STREQUAL "ibus")
  set(_vinput_pkg_base "ibus-vinput")
  set(_vinput_pkg_summary "Voice input for IBus with local/cloud ASR and LLM post-processing")
  set(_vinput_deb_frontend_dep "ibus")
  set(_vinput_rpm_frontend_dep "ibus")
elseif (_vinput_pkg_frontend STREQUAL "core")
  set(_vinput_pkg_base "vinput-core")
  set(_vinput_pkg_summary "Voice input daemon, CLI, and GUI for Linux desktops")
  set(_vinput_deb_frontend_dep "")
  set(_vinput_rpm_frontend_dep "")
else ()
  message(
    FATAL_ERROR
      "VINPUT_PACKAGE_FRONTEND must be one of 'auto', 'fcitx5', 'fcitx4', 'ibus', or 'core'"
  )
endif ()

set(VINPUT_PACKAGE_DESCRIPTION_SUMMARY
    "${_vinput_pkg_summary}"
    CACHE STRING "Short description used by generated distro packages"
)

string(REPLACE "-" "~" VINPUT_DEBIAN_UPSTREAM_VERSION "${PROJECT_VERSION}")
set(VINPUT_DEBIAN_EXACT_VERSION "${VINPUT_DEBIAN_UPSTREAM_VERSION}-${VINPUT_PACKAGE_RELEASE}")
set(VINPUT_RPM_EXACT_VERSION "${PROJECT_VERSION}-${VINPUT_PACKAGE_RELEASE}")

if (NOT VINPUT_ENABLE_LOCAL_ASR)
  set(_vinput_pkg_name "${_vinput_pkg_base}-lite")
else ()
  set(_vinput_pkg_name "${_vinput_pkg_base}")
endif ()

set(_vinput_all_variants
    fcitx5-vinput
    fcitx5-vinput-lite
    fcitx4-vinput
    fcitx4-vinput-lite
    ibus-vinput
    ibus-vinput-lite
)
list(REMOVE_ITEM _vinput_all_variants "${_vinput_pkg_name}")
string(JOIN ", " _vinput_deb_conflicts ${_vinput_all_variants})

set(CPACK_PACKAGE_NAME "${_vinput_pkg_name}")
set(CPACK_PACKAGE_VENDOR "vinput-universe")
set(CPACK_PACKAGE_CONTACT "${VINPUT_PACKAGE_CONTACT}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${_vinput_pkg_summary}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "vinput")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
if (VINPUT_PACKAGE_HOMEPAGE_URL)
  set(CPACK_PACKAGE_HOMEPAGE_URL "${VINPUT_PACKAGE_HOMEPAGE_URL}")
endif ()

# Bundle only core + the selected frontend into a single self-contained package.
set(CPACK_INSTALL_CMAKE_PROJECTS)
if (VINPUT_BUILD_CORE)
  list(APPEND CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};core;/")
endif ()
if (NOT _vinput_pkg_frontend STREQUAL "core")
  list(APPEND CPACK_INSTALL_CMAKE_PROJECTS
       "${CMAKE_BINARY_DIR};${PROJECT_NAME};${_vinput_pkg_frontend};/"
  )
endif ()

# Debian package metadata
set(CPACK_DEB_COMPONENT_INSTALL OFF)
set(CPACK_DEBIAN_PACKAGE_NAME "${_vinput_pkg_name}")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${VINPUT_PACKAGE_CONTACT}")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "${_vinput_deb_frontend_dep}")
set(CPACK_DEBIAN_PACKAGE_CONFLICTS "${_vinput_deb_conflicts}")
set(CPACK_DEBIAN_PACKAGE_REPLACES "${_vinput_deb_conflicts}")
if (NOT VINPUT_ENABLE_LOCAL_ASR)
  set(CPACK_DEBIAN_PACKAGE_PROVIDES "${_vinput_pkg_base} (= ${VINPUT_DEBIAN_EXACT_VERSION})")
endif ()
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "pulseaudio | pipewire-pulse, libopus0")
set(CPACK_DEBIAN_PACKAGE_VERSION "${VINPUT_DEBIAN_UPSTREAM_VERSION}")
set(CPACK_DEBIAN_PACKAGE_RELEASE "${VINPUT_PACKAGE_RELEASE}")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

# RPM package metadata
set(CPACK_RPM_COMPONENT_INSTALL OFF)
set(CPACK_RPM_PACKAGE_NAME "${_vinput_pkg_name}")
if (_vinput_rpm_frontend_dep)
  set(CPACK_RPM_PACKAGE_REQUIRES "${_vinput_rpm_frontend_dep}")
endif ()
set(CPACK_RPM_PACKAGE_CONFLICTS "${_vinput_deb_conflicts}")
if (NOT VINPUT_ENABLE_LOCAL_ASR)
  set(CPACK_RPM_PACKAGE_PROVIDES "${_vinput_pkg_base} = ${VINPUT_RPM_EXACT_VERSION}")
endif ()
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)

include(CPack)
