add_library(bw2_studio_creature_editor STATIC Commands.cpp Editor.cpp Playback.cpp Design.cpp Setup.cpp)
target_link_libraries(bw2_studio_creature_editor PUBLIC bw2_studio_editor PRIVATE bw2_warnings)
