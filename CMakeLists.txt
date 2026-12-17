cmake_minimum_required(VERSION 3.20)
project(OrbitPop VERSION 1.6.0 LANGUAGES CXX)

include(CTest)
option(MN1_BUILD_SAMPLE "Bundle the MN1 diagnostic beside the game" ON)
option(MN1_BUILD_TESTS "Build bundled MN1 mock OpenXR tests" ${BUILD_TESTING})
set(kit "${CMAKE_CURRENT_SOURCE_DIR}/third_party/MN1Kit")
if(WIN32 OR MN1_BUILD_TESTS)
  add_subdirectory(third_party/MN1Kit)
endif()

add_library(orbit_audio STATIC audio_decode.cpp local_chart.cpp)
target_compile_features(orbit_audio PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(orbit_audio PRIVATE /utf-8 /bigobj)
endif()

if(WIN32)
  enable_language(C RC)
  set(vendor "${kit}/runtime/vendor")
  # The optional OpenXR D3D11 binding keeps the same two GL array layers.
  target_sources(mn1_opengl PRIVATE dxbridge/xrd3d.cpp)
  target_include_directories(mn1_opengl PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/dxbridge" "${vendor}/glad/include")
  target_compile_definitions(mn1_opengl PRIVATE HIYORI_D3D11)
  target_link_libraries(mn1_opengl PRIVATE d3d11 dxgi)

  add_executable(OrbitPop WIN32 orbit.rc audio_mf.cpp main.cpp avatar.cpp image.cpp "${vendor}/glad/src/gl.c")
  set_source_files_properties(orbit.rc PROPERTIES COMPILE_DEFINITIONS
    "ORBIT_MAJOR=${PROJECT_VERSION_MAJOR};ORBIT_MINOR=${PROJECT_VERSION_MINOR};ORBIT_PATCH=${PROJECT_VERSION_PATCH}")
  target_compile_features(OrbitPop PRIVATE cxx_std_17)
  target_compile_definitions(OrbitPop PRIVATE
    NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_include_directories(OrbitPop PRIVATE
    third_party "${kit}/runtime/include" "${vendor}" "${vendor}/glad/include")
  target_link_libraries(OrbitPop PRIVATE
    orbit_audio mn1::opengl ole32 comdlg32 mfuuid shell32 winmm xinput9_1_0 gdi32 opengl32 user32 advapi32)
  if(MSVC)
    target_compile_options(OrbitPop PRIVATE /utf-8 /bigobj)
  elseif(MINGW)
    target_link_options(OrbitPop PRIVATE -municode -static $<$<CONFIG:Release>:-s>)
  endif()

  mn1_copy_loader(OrbitPop)
  # Refresh resources even when the application does not need relinking.
  add_custom_target(orbit_resources
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:OrbitPop>/avatars"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:OrbitPop>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_CURRENT_SOURCE_DIR}/licenses" "$<TARGET_FILE_DIR:OrbitPop>/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${kit}/runtime/licenses" "$<TARGET_FILE_DIR:OrbitPop>/licenses"
    VERBATIM)
  add_dependencies(OrbitPop orbit_resources)

  install(TARGETS OrbitPop RUNTIME DESTINATION .)
  if(TARGET MN1Check)
    # Only the bundled diagnostic links the Orbit Pop D3D11 bridge.
    target_compile_definitions(MN1Check PRIVATE ORBIT_MN1_CHECK)
    target_include_directories(MN1Check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(MN1Check PRIVATE advapi32)
    add_dependencies(OrbitPop MN1Check)
    install(TARGETS MN1Check RUNTIME DESTINATION .)
  endif()
  install(FILES "$<TARGET_PROPERTY:mn1_opengl,MN1_LOADER>" DESTINATION .)
  install(DIRECTORY assets licenses "${kit}/runtime/licenses" DESTINATION .)
  # Personal avatars placed in the source tree must stay out of new packages.
  install(FILES avatars/README.txt DESTINATION avatars)
  install(FILES Music/README.txt DESTINATION Music)
  install(FILES README.md Check-3D-Array.cmd Check-3D-OpenGL.cmd DESTINATION .)
endif()

if(BUILD_TESTING)
  function(orbit_test name file)
    add_executable(${name} "${file}")
    target_compile_features(${name} PRIVATE cxx_std_17)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    if(MSVC)
      target_compile_options(${name} PRIVATE /utf-8 /UNDEBUG)
    else()
      target_compile_options(${name} PRIVATE -UNDEBUG)
    endif()
    if(MINGW)
      target_link_options(${name} PRIVATE -static)
    endif()
    add_test(NAME ${name} COMMAND ${name})
  endfunction()
  orbit_test(audio_decode_test tests/audio_decode_test.cpp)
  target_link_libraries(audio_decode_test PRIVATE orbit_audio)
  orbit_test(music_library_test tests/music_library_test.cpp)
  target_link_libraries(music_library_test PRIVATE orbit_audio)
  orbit_test(local_chart_test tests/local_chart_test.cpp)
  target_link_libraries(local_chart_test PRIVATE orbit_audio)
  orbit_test(head_test tests/head_test.cpp)
  orbit_test(launch_test tests/launch_test.cpp)
  target_include_directories(launch_test PRIVATE "${kit}/include")
  orbit_test(game_test tests/game_test.cpp)
  orbit_test(dualsense_test tests/dualsense_test.cpp)
  orbit_test(music_test tools/music_test.cpp)
  orbit_test(scores_test tests/scores_test.cpp)
  orbit_test(live_test tests/live_test.cpp)
endif()

option(ORBIT_EGL_TEST "Render stereo and UI tests on a headless Linux host" OFF)
if(ORBIT_EGL_TEST AND BUILD_TESTING)
  enable_language(C)
  find_path(EGL_HEADERS EGL/egl.h REQUIRED)
  find_library(EGL_LIB NAMES EGL libEGL.so.1 REQUIRED)
  set(vendor "${kit}/runtime/vendor")
  add_executable(dxbridge_test dxbridge/transfer_test.cpp "${vendor}/glad/src/gl.c")
  target_compile_features(dxbridge_test PRIVATE cxx_std_17)
  target_include_directories(dxbridge_test PRIVATE "${vendor}/glad/include" "${EGL_HEADERS}")
  target_link_libraries(dxbridge_test PRIVATE "${EGL_LIB}")
  add_test(NAME dxbridge_transfer COMMAND dxbridge_test)
  set_tests_properties(dxbridge_transfer PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")

  orbit_test(avatar_source_test tests/avatar_source_test.cpp)
  target_sources(avatar_source_test PRIVATE image.cpp "${vendor}/glad/src/gl.c")
  target_include_directories(avatar_source_test PRIVATE third_party "${vendor}" "${vendor}/glad/include")
  orbit_test(avatar_library_test tests/avatar_library_test.cpp)
  target_include_directories(avatar_library_test PRIVATE third_party "${vendor}" "${vendor}/glad/include")
  orbit_test(legacy_avatar_test tests/legacy_avatar_test.cpp)
  target_sources(legacy_avatar_test PRIVATE avatar.cpp image.cpp "${vendor}/glad/src/gl.c")
  target_include_directories(legacy_avatar_test PRIVATE third_party "${vendor}" "${vendor}/glad/include")
  add_executable(orbit_preview tools/preview.cpp avatar.cpp image.cpp "${vendor}/glad/src/gl.c")
  target_compile_features(orbit_preview PRIVATE cxx_std_17)
  target_include_directories(orbit_preview PRIVATE
    . third_party "${kit}/include" "${vendor}" "${vendor}/glad/include" "${EGL_HEADERS}")
  target_link_libraries(orbit_preview PRIVATE orbit_audio "${EGL_LIB}")
  add_test(NAME stereo_render COMMAND orbit_preview)
  add_test(NAME concert_layouts COMMAND orbit_preview --layouts)
  add_test(NAME live_stereo COMMAND orbit_preview --show)
  set_tests_properties(stereo_render concert_layouts live_stereo PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    ENVIRONMENT "EGL_PLATFORM=surfaceless")
endif()
