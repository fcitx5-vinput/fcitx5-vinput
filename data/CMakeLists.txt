# data/CMakeLists.txt Installation of static assets, default configuration, man pages, and shell
# completions.

install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/default-config.json
  DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/vinput
  COMPONENT core
)

# Manual pages (English)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/man/en/vinput.1
        ${CMAKE_CURRENT_SOURCE_DIR}/man/en/vinput-daemon.1
        ${CMAKE_CURRENT_SOURCE_DIR}/man/en/vinput-gui.1
  DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
  COMPONENT core
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/man/en/vinput-config.5
  DESTINATION ${CMAKE_INSTALL_MANDIR}/man5
  COMPONENT core
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/man/en/vinput.7
  DESTINATION ${CMAKE_INSTALL_MANDIR}/man7
  COMPONENT core
)

# Manual pages (Simplified Chinese)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/man/zh_CN/vinput.1
        ${CMAKE_CURRENT_SOURCE_DIR}/man/zh_CN/vinput-daemon.1
        ${CMAKE_CURRENT_SOURCE_DIR}/man/zh_CN/vinput-gui.1
  DESTINATION ${CMAKE_INSTALL_MANDIR}/zh_CN/man1
  COMPONENT core
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/man/zh_CN/vinput-config.5
  DESTINATION ${CMAKE_INSTALL_MANDIR}/zh_CN/man5
  COMPONENT core
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/man/zh_CN/vinput.7
  DESTINATION ${CMAKE_INSTALL_MANDIR}/zh_CN/man7
  COMPONENT core
)

# Shell completions
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/completions/bash/vinput
  DESTINATION ${CMAKE_INSTALL_DATADIR}/bash-completion/completions
  COMPONENT core
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/completions/zsh/_vinput
  DESTINATION ${CMAKE_INSTALL_DATADIR}/zsh/site-functions
  COMPONENT core
)
install(
  FILES ${CMAKE_CURRENT_SOURCE_DIR}/completions/fish/vinput.fish
  DESTINATION ${CMAKE_INSTALL_DATADIR}/fish/vendor_completions.d
  COMPONENT core
)

# Udev rules for hardware triggers
option(VINPUT_INSTALL_UDEV_RULES "Install udev rules for hardware triggers" ON)
if (VINPUT_INSTALL_UDEV_RULES)
  if (NOT DEFINED UDEV_RULES_DIR)
    set(UDEV_RULES_DIR
        "lib/udev/rules.d"
        CACHE PATH "Install directory for udev rules (relative or absolute)"
    )
  endif ()

  install(
    FILES ${CMAKE_CURRENT_SOURCE_DIR}/udev/70-vinput.rules
    DESTINATION "${UDEV_RULES_DIR}"
    COMPONENT core
  )
endif ()
