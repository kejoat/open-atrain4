# One library per module; lower layers never link higher ones (docs/plan.md section 2).
# Modules are added when their first work package starts.

add_subdirectory(core)      # logging, crash handler, fixed-width math, version info
add_subdirectory(formats)
add_subdirectory(content)   # edition database, identification, importer
add_subdirectory(mods)      # mod.json manifest parser and validator (mod system, M8)
add_subdirectory(world)     # map model: map/save folders, cell/height accessors, sprite variant rules
add_subdirectory(sim)       # deterministic simulation: clock, RNG, economy, bank (no SDL; depends on core only)
add_subdirectory(scripting) # Lua 5.5 sandbox (M8.7), Lua side of the sim hooks (M8.8), Lua API v1 sim + ui (M8.9)
add_subdirectory(save)      # original-format map/save folders: AV.DAT codec, 16-file set, new game, OPENA4.JSON sidecar
add_subdirectory(editor)    # map editor core: Document, commands, transactions, undo, journal, autosave (no SDL/ImGui)
add_subdirectory(mapgen)    # random map generator on top of the editor core (#265)
add_subdirectory(render)  # indexed framebuffer, palette conversion, scaling rules, isometric map view (no SDL)
add_subdirectory(ui)        # window system: A4.FMT windows, input routing, cursor, message box, title/System menu (no SDL)
add_subdirectory(platform)  # the only SDL3 user: window, events, audio device, frame pacing, ImGui backends
add_subdirectory(editor_ui)  # map editor shell: ImGui panels, picking, overlays, shortcuts (openA4 --editor)
add_subdirectory(cli)       # openA4-cli: import, identify, self-tests (headless)
add_subdirectory(viewer)    # openA4-viewer: asset viewer / platform diagnostics
add_subdirectory(app)       # openA4: the game (title, System menu, map screen, simulation loop, bank/report windows)
