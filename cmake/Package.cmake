# This target exists only for the standalone editor. No installed SDK is required or packaged.
get_filename_component(sdl_cmake "${SDL3_DIR}" REALPATH)
find_file(SDL_NOTICE NAMES LICENSE.txt LICENSE
  PATHS "${sdl_cmake}/.." "${sdl_cmake}/../../.." "${sdl_cmake}/../../../.." "${sdl_cmake}/../../../share/licenses/SDL3"
  NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if(APPLE)
  set(executable "$<TARGET_BUNDLE_DIR:studio>")
else()
  set(executable "$<TARGET_FILE:studio>")
endif()
set(runtime "")
if(WIN32 AND TARGET SDL3::SDL3-shared)
  set(runtime "$<TARGET_FILE:SDL3::SDL3-shared>")
endif()
add_custom_target(studio_package
  COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/package.py"
    "${executable}" "${PROJECT_BINARY_DIR}/packages" "${PROJECT_VERSION}"
    "${imgui_SOURCE_DIR}/LICENSE.txt" "${SDL_NOTICE}" "${runtime}"
  DEPENDS studio VERBATIM)
