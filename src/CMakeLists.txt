# One library per module; lower layers never link higher ones (docs/plan.md section 2).
# Modules are added when their first work package starts.

add_subdirectory(core)      # logging, crash handler, fixed-width math, version info
add_subdirectory(formats)
add_subdirectory(content)   # edition database, identification, importer
add_subdirectory(cli)       # openA4-cli: import, identify, self-tests (headless)
