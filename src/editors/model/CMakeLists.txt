add_library(bw2_studio_model_editor STATIC Commands.cpp Editor.cpp Editing.cpp PointsPanel.cpp Sample.cpp ArchivePanel.cpp)
target_link_libraries(bw2_studio_model_editor PUBLIC bw2_studio_editor PRIVATE bw2_warnings)
