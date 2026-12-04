# render: 8-bit indexed framebuffer, palette conversion, scaling rules (ADR 0007), the isometric map view. No SDL
# (that is platform's job).
openA4_add_module(render
    SOURCES
        src/framebuffer.cpp
        src/map_view.cpp
        src/scaling.cpp
    DEPS oa4::core oa4::formats oa4::world)
