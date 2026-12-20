cmake_minimum_required(VERSION 3.20)
project(OrbitPop VERSION 2.10.0 LANGUAGES CXX)

include(CTest)
option(MN1_BUILD_SAMPLE "Bundle the MN1 diagnostic beside the game" ON)
option(MN1_BUILD_TESTS "Build bundled MN1 mock OpenXR tests" ${BUILD_TESTING})
option(ORBIT_EGL_TEST "Render stereo and UI tests on a headless Linux host" OFF)
set(kit "${PROJECT_SOURCE_DIR}/third_party/MN1Kit")
set(vendor "${kit}/runtime/vendor")
if(WIN32 OR MN1_BUILD_TESTS)
  add_subdirectory(third_party/MN1Kit)
endif()

add_library(orbit_core INTERFACE)
target_compile_features(orbit_core INTERFACE cxx_std_17)
target_include_directories(orbit_core INTERFACE src)
if(MSVC)
  target_compile_options(orbit_core INTERFACE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/bigobj>")
endif()
if(WIN32)
  target_compile_definitions(orbit_core INTERFACE
    NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

find_package(Threads REQUIRED)
add_library(orbit_audio STATIC src/audio/audio_decode.cpp src/audio/local_chart.cpp)
target_link_libraries(orbit_audio PUBLIC orbit_core Threads::Threads)
target_include_directories(orbit_audio PRIVATE third_party)

if(WIN32 OR (ORBIT_EGL_TEST AND BUILD_TESTING))
  enable_language(C)
  add_library(orbit_graphics STATIC src/avatar/avatar.cpp src/render/image.cpp "${vendor}/glad/src/gl.c")
  target_include_directories(orbit_graphics PUBLIC third_party "${vendor}" "${vendor}/glad/include")
  target_link_libraries(orbit_graphics PUBLIC orbit_core)
endif()

if(WIN32)
  enable_language(RC)
  target_sources(mn1_opengl PRIVATE src/xr/xrd3d.cpp)
  target_include_directories(mn1_opengl PRIVATE "${PROJECT_SOURCE_DIR}/src/xr" "${vendor}/glad/include")
  target_compile_definitions(mn1_opengl PRIVATE HIYORI_D3D11)
  target_link_libraries(mn1_opengl PRIVATE d3d11 dxgi)

  add_executable(OrbitPop WIN32 src/app/main.cpp src/app/app.cpp src/app/menu.cpp src/app/orbit.rc src/audio/audio_mf.cpp)
  set_source_files_properties(src/app/orbit.rc PROPERTIES COMPILE_DEFINITIONS
    "ORBIT_MAJOR=${PROJECT_VERSION_MAJOR};ORBIT_MINOR=${PROJECT_VERSION_MINOR};ORBIT_PATCH=${PROJECT_VERSION_PATCH}")
  target_include_directories(OrbitPop PRIVATE "${kit}/runtime/include" "$<$<COMPILE_LANGUAGE:RC>:${PROJECT_SOURCE_DIR}>")
  target_link_libraries(OrbitPop PRIVATE orbit_graphics orbit_audio mn1::opengl
    ole32 comdlg32 mfuuid shell32 winmm xinput9_1_0 gdi32 opengl32 user32 advapi32)
  if(MINGW)
    target_link_options(OrbitPop PRIVATE -municode -static $<$<CONFIG:Release>:-s>)
  endif()

  mn1_copy_loader(OrbitPop)
  # Use the same allowlist for development and installation. Never copy user content.
  set(resources assets/Melo.vrm assets/Seren.vrm assets/Lumi.vrm assets/type.png assets/orbit.ico)
  add_custom_target(orbit_resources
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:OrbitPop>/avatars" "$<TARGET_FILE_DIR:OrbitPop>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${resources} "$<TARGET_FILE_DIR:OrbitPop>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory licenses "$<TARGET_FILE_DIR:OrbitPop>/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${kit}/runtime/licenses" "$<TARGET_FILE_DIR:OrbitPop>/licenses"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" VERBATIM)
  add_dependencies(OrbitPop orbit_resources)
  install(TARGETS OrbitPop RUNTIME DESTINATION .)
  if(TARGET MN1Check)
    target_compile_definitions(MN1Check PRIVATE ORBIT_MN1_CHECK)
    target_include_directories(MN1Check PRIVATE "${PROJECT_SOURCE_DIR}/src/xr")
    target_link_libraries(MN1Check PRIVATE advapi32)
    add_dependencies(OrbitPop MN1Check)
    install(TARGETS MN1Check RUNTIME DESTINATION .)
  endif()
  install(FILES "$<TARGET_PROPERTY:mn1_opengl,MN1_LOADER>" DESTINATION .)
  install(FILES ${resources} DESTINATION assets)
  install(DIRECTORY licenses "${kit}/runtime/licenses" DESTINATION .)
  install(FILES avatars/README.txt DESTINATION avatars)
  install(FILES Music/README.txt DESTINATION Music)
  install(FILES README.md scripts/Check-3D-Array.cmd scripts/Check-3D-OpenGL.cmd DESTINATION .)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
