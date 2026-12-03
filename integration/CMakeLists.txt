install(
    FILES
        dbus-1/services/org.novaos.Backup1.service
        dbus-1/services/org.novaos.Performance1.service
        dbus-1/services/org.novaos.Security1.service
        dbus-1/services/org.novaos.Updater1.service
        dbus-1/services/org.novaos.Shell1.service
        dbus-1/services/org.novaos.Settings1.service
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/services"
)

install(
    FILES
        dbus-1/session.d/org.novaos.Daemons.conf
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/session.d"
)

install(
    FILES
        dbus-1/system.d/org.novaos.SystemReservation.conf
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/system.d"
)

install(
    FILES
        polkit-1/actions/org.novaos.backup.policy
        polkit-1/actions/org.novaos.performance.policy
        polkit-1/actions/org.novaos.security.policy
        polkit-1/actions/org.novaos.updater.policy
    DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions"
)

install(
    FILES
        systemd/user/nova-backup-daemon.service
        systemd/user/nova-performance-daemon.service
        systemd/user/nova-security-daemon.service
        systemd/user/nova-updater-daemon.service
        systemd/user/nova-kwin-wayland.service
        systemd/user/nova-shell.service
        systemd/user/nova-session.target
    DESTINATION "lib/systemd/user"
)

install(
    FILES
        tmpfiles.d/novaos.conf
    DESTINATION "lib/tmpfiles.d"
)

install(
    FILES
        sddm/90-nova-wayland.conf
    DESTINATION "lib/sddm/sddm.conf.d"
)

install(
    FILES
        session/nova-wayland.desktop
    DESTINATION "${CMAKE_INSTALL_DATADIR}/wayland-sessions"
)

install(
    PROGRAMS
        session/nova-wayland-session
    DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

install(
    FILES
        selinux/nova_os.te
        selinux/nova_os.fc
    DESTINATION "${CMAKE_INSTALL_DATADIR}/selinux/packages/nova"
)

find_program(NOVA_CHECKMODULE_EXECUTABLE checkmodule)
find_program(NOVA_SEMODULE_PACKAGE_EXECUTABLE semodule_package)
if(NOVA_CHECKMODULE_EXECUTABLE AND NOVA_SEMODULE_PACKAGE_EXECUTABLE)
    set(NOVA_SELINUX_BIN_DIR "${CMAKE_CURRENT_BINARY_DIR}/selinux")
    file(MAKE_DIRECTORY "${NOVA_SELINUX_BIN_DIR}")
    set(NOVA_SELINUX_MOD "${NOVA_SELINUX_BIN_DIR}/nova_os.mod")
    set(NOVA_SELINUX_PP "${NOVA_SELINUX_BIN_DIR}/nova_os.pp")

    add_custom_command(
        OUTPUT "${NOVA_SELINUX_MOD}"
        COMMAND "${NOVA_CHECKMODULE_EXECUTABLE}" -M -m -o "${NOVA_SELINUX_MOD}"
                "${CMAKE_CURRENT_SOURCE_DIR}/selinux/nova_os.te"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/selinux/nova_os.te"
        COMMENT "Compiling Nova OS SELinux policy module (nova_os.mod)"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${NOVA_SELINUX_PP}"
        COMMAND "${NOVA_SEMODULE_PACKAGE_EXECUTABLE}" -o "${NOVA_SELINUX_PP}"
                -m "${NOVA_SELINUX_MOD}"
                -f "${CMAKE_CURRENT_SOURCE_DIR}/selinux/nova_os.fc"
        DEPENDS "${NOVA_SELINUX_MOD}" "${CMAKE_CURRENT_SOURCE_DIR}/selinux/nova_os.fc"
        COMMENT "Packaging Nova OS SELinux policy package (nova_os.pp)"
        VERBATIM
    )
    add_custom_target(nova_selinux_policy ALL DEPENDS "${NOVA_SELINUX_PP}")

    install(
        FILES "${NOVA_SELINUX_PP}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/selinux/packages/nova"
    )
endif()
