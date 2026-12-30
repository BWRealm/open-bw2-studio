# Both the script pane and the map editor draw and pick against the same canvas.
add_library(bw2_studio_canvas STATIC Canvas.cpp Handles.cpp ScriptMap.cpp Travel.cpp RoadTool.cpp WallTool.cpp WallGhost.cpp
  WalkTool.cpp WalkOverlay.cpp WalkGeometry.cpp PatchTool.cpp)
target_link_libraries(bw2_studio_canvas PUBLIC bw2_studio_editor PRIVATE bw2_warnings)

add_library(bw2_studio_land_editor STATIC Commands.cpp MapEditor.cpp Workspace.cpp Heightmap.cpp HeightDialog.cpp Materials.cpp Project.cpp
  MapTools.cpp ForestPanel.cpp RoadPanel.cpp WallPanel.cpp WalkPanel.cpp PatchPanel.cpp Inspector.cpp Play.cpp)
target_link_libraries(bw2_studio_land_editor PUBLIC bw2_studio_canvas bw2_studio_challenge_editor PRIVATE bw2_warnings)
