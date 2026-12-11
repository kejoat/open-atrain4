# render: 8-bit indexed framebuffer, palette conversion, scaling rules (ADR 0007), the isometric map view, its camera,
# the title edge fill, the dialog enlargement of larger text, the focus view of full-screen screens, the season/hour palette choice, the satellite map and screen -> cell picking (map editor). No SDL (platform's job).
openA4_add_module(render
    SOURCES
        src/camera.cpp
        src/dialog_zoom.cpp
        src/edge_fill.cpp
        src/focus_view.cpp
        src/framebuffer.cpp
        src/full_map.cpp
        src/ghost.cpp
        src/hd_canvas.cpp
        src/hd_map.cpp
        src/magnify.cpp
        src/map_palette.cpp
        src/map_view.cpp
        src/overlay.cpp
        src/paint_region.cpp
        src/picking.cpp
        src/pointer_overlay.cpp
        src/satellite.cpp
        src/display_effects.cpp
        src/scaling.cpp
    DEPS oa4::core oa4::formats oa4::world)
