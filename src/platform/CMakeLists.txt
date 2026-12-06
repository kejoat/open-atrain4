# platform: the only module that uses SDL3 (window, events, audio device, frame pacing) and the Dear ImGui
# backends (plan section 2 "Platform.Sdl", ADR 0015). Its public headers expose no SDL or ImGui types.
find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

openA4_add_module(platform
    SOURCES
        src/platform.cpp
        src/dialogs.cpp
        src/window.cpp
        src/events.cpp
        src/audio.cpp
        src/frame_pacer.cpp
        src/restart.cpp
    DEPS oa4::core oa4::render)
target_link_libraries(oa4_platform PRIVATE SDL3::SDL3 imgui::imgui)
if(WIN32)
    target_link_libraries(oa4_platform PRIVATE shell32)  # CommandLineToArgvW (restart.cpp)
endif()
