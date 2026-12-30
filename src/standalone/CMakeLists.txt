add_library(studio_source STATIC Source.cpp Buffer.cpp)
target_include_directories(studio_source PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(studio_source_ui STATIC Editor.cpp CodeView.cpp)
target_link_libraries(studio_source_ui PUBLIC studio_source studio_imgui)
add_executable(studio MACOSX_BUNDLE Main.cpp)
target_link_libraries(studio PRIVATE studio_source_ui)
set_target_properties(studio PROPERTIES OUTPUT_NAME "OpenBW2Studio")
if(MSVC)
  target_compile_options(studio PRIVATE /utf-8)
endif()

if(BUILD_TESTING)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../tests/standalone" "${CMAKE_CURRENT_BINARY_DIR}/tests")
endif()

if(COMMAND studio_bundle)
  studio_bundle(studio)
endif()
