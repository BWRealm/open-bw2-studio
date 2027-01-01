# The desktop shell owns navigation. Tests use the same workspace without the executable entry point.
add_library(studio_ui STATIC Workspace.cpp)
target_include_directories(studio_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(studio_ui PUBLIC studio_display bw2_studio_land_editor bw2_studio_model_editor bw2_studio_creature_editor PRIVATE bw2_warnings)

add_executable(studio WIN32 MACOSX_BUNDLE Main.cpp)
target_link_libraries(studio PRIVATE studio_ui bw2_warnings)
set_target_properties(studio PROPERTIES OUTPUT_NAME "OpenBW2Studio")
studio_bundle(studio)
