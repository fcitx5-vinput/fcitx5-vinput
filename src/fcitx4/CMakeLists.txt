set(VINPUT_FCITX4_ADDON_DIR
    "${CMAKE_INSTALL_LIBDIR}/fcitx"
    CACHE PATH "Install directory for the Fcitx4 addon shared library"
)
set(VINPUT_FCITX4_ADDON_CONF_DIR
    "${CMAKE_INSTALL_DATAROOTDIR}/fcitx/addon"
    CACHE PATH "Install directory for the Fcitx4 addon descriptor"
)
set(VINPUT_FCITX4_CONFIGDESC_DIR
    "${CMAKE_INSTALL_DATAROOTDIR}/fcitx/configdesc"
    CACHE PATH "Install directory for the Fcitx4 config description"
)

add_library(
  fcitx4-vinput MODULE
  dbus_client.cpp
  fcitx4_config.cpp
  palette.cpp
  vinput_module.cpp
)

set_target_properties(
  fcitx4-vinput
  PROPERTIES
    PREFIX ""
    OUTPUT_NAME "fcitx-vinput"
)

target_include_directories(fcitx4-vinput PRIVATE "${CMAKE_SOURCE_DIR}/src")

target_link_libraries(fcitx4-vinput PRIVATE config PkgConfig::FCITX4 PkgConfig::SDBUS)

install(
  TARGETS fcitx4-vinput
  DESTINATION "${VINPUT_FCITX4_ADDON_DIR}"
  COMPONENT fcitx4
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/fcitx-vinput.conf
  DESTINATION "${VINPUT_FCITX4_ADDON_CONF_DIR}"
  COMPONENT fcitx4
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/fcitx-vinput.desc
  DESTINATION "${VINPUT_FCITX4_CONFIGDESC_DIR}"
  COMPONENT fcitx4
)
