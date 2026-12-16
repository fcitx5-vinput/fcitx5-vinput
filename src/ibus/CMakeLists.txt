set(VINPUT_IBUS_COMPONENT_DIR
    "${CMAKE_INSTALL_DATAROOTDIR}/ibus/component"
    CACHE PATH "Install directory for the IBus component XML descriptor"
)
set(VINPUT_IBUS_ENGINE_EXECUTABLE "${CMAKE_INSTALL_FULL_LIBEXECDIR}/ibus-engine-vinput")

configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/vinput.xml.in
  ${CMAKE_CURRENT_BINARY_DIR}/vinput.xml
  @ONLY
)

add_executable(
  ibus-engine-vinput config/ibus_config.cpp core/vinput_engine.cpp dbus/dbus_client.cpp
                     input/key_handler.cpp main.cpp menu/menu_view.cpp
)

target_include_directories(ibus-engine-vinput PRIVATE "${CMAKE_SOURCE_DIR}/src")

target_link_libraries(ibus-engine-vinput PRIVATE config frontend PkgConfig::IBUS)

install(
  TARGETS ibus-engine-vinput
  DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}"
  COMPONENT ibus
)
install(
  FILES ${CMAKE_CURRENT_BINARY_DIR}/vinput.xml
  DESTINATION "${VINPUT_IBUS_COMPONENT_DIR}"
  COMPONENT ibus
)
