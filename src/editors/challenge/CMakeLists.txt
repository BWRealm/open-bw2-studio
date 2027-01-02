add_library(bw2_studio_challenge_editor STATIC ScriptPane.cpp ScriptRecovery.cpp ScriptSections.cpp ScriptText.cpp
  ScriptBuild.cpp ScriptDebug.cpp ScriptLayout.cpp ScriptPlayback.cpp ScriptPreview.cpp
  ScriptAI.cpp ScriptSDK.cpp ScriptFind.cpp ScriptPins.cpp ScriptTabs.cpp ScriptInsert.cpp ScriptLinks.cpp)
target_link_libraries(bw2_studio_challenge_editor PUBLIC bw2_studio_canvas PRIVATE bw2_warnings)
