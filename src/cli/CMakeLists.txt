# openA4-cli: headless command-line tool (import, identify, self-tests); used by the installer and by tests.
add_executable(openA4-cli main.cpp)
target_link_libraries(openA4-cli PRIVATE oa4::core)
openA4_configure_target(openA4-cli)
