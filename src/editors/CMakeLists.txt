# Editor headers are addressed as editors/<module>/<header> from the application and sibling modules.
add_library(bw2_studio_editor INTERFACE)
target_include_directories(bw2_studio_editor INTERFACE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(bw2_studio_editor INTERFACE OpenBW2StudioSDK::Desktop)

add_subdirectory(model)
add_subdirectory(creature)
add_subdirectory(land)
add_subdirectory(challenge)
