# Install layout of a release (ADR 0018), the input of the Windows installer and the Linux AppImage
# (packaging/, docs/building.md "Release packages"): `cmake --install <build> --prefix <stage>` gives
#
#   bin/openA4[.exe], bin/openA4-cli[.exe]   the game and the command-line tool (import, identify)
#   bin/*.dll                                Windows: the MSVC runtime, app-local (vcpkg triplet x64-windows-static-md)
#   share/doc/OpenA4/                        LICENSE, COMMERCIAL.md, THIRD_PARTY_NOTICES.md, README.md
#   share/doc/OpenA4/licenses/<port>.txt     the licence of every vcpkg library in the build (from vcpkg's share/)
#
# No game data: the player imports an own copy on the first start (docs/installer.md).
include(GNUInstallDirs)

install(TARGETS openA4 openA4-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES LICENSE COMMERCIAL.md THIRD_PARTY_NOTICES.md README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})

# Licence texts of the libraries linked into the programs, exactly as vcpkg recorded them for this build. Catch2 and
# vcpkg's own helper ports are build tools, not part of the programs.
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    file(GLOB oa4_port_licences "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
    foreach(licence IN LISTS oa4_port_licences)
        get_filename_component(port_dir "${licence}" DIRECTORY)
        get_filename_component(port "${port_dir}" NAME)
        if(port STREQUAL "catch2" OR port MATCHES "^vcpkg-")
            continue()
        endif()
        install(FILES "${licence}" DESTINATION "${CMAKE_INSTALL_DOCDIR}/licenses" RENAME "${port}.txt")
    endforeach()
else()
    message(WARNING "not a vcpkg build: the release layout will lack the third-party licence texts")
endif()

# Windows: the Visual C++ runtime DLLs next to the programs (app-local, no separate redistributable to install).
if(MSVC AND NOT OPENA4_SANITIZE)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)  # the Universal CRT is part of Windows 10 and 11
    include(InstallRequiredSystemLibraries)
endif()
