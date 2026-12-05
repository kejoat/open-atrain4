# ui: the original's window system on the 8-bit framebuffer: A4.FMT windows, background stack, hit boxes and input
# routing, software cursor, message box, status clock, title/System menu flow, map screen layout (widescreen) and map
# scrolling. No SDL: input arrives as the platform-independent events of input.hpp (docs/spec/ui.md). Depends on
# core, formats and render.
openA4_add_module(ui
    SOURCES
        src/canvas.cpp
        src/clock.cpp
        src/cursor.cpp
        src/desktop.cpp
        src/fmt_window.cpp
        src/hit.cpp
        src/hover.cpp
        src/input.cpp
        src/layer_plane.cpp
        src/map_frame.cpp
        src/map_layout.cpp
        src/map_scroll.cpp
        src/message.cpp
        src/picture_show.cpp
        src/number_print.cpp
        src/system_menu.cpp
        src/tile_picture.cpp
        src/title_flow.cpp
        src/window_stack.cpp
    DEPS oa4::core oa4::formats oa4::render)
