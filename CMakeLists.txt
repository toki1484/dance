cmake_minimum_required(VERSION 3.20)
project(OrbitPop VERSION 1.0.0 LANGUAGES CXX)

include(CTest)
option(MN1_BUILD_TESTS "Build bundled MN1 mock OpenXR tests" ${BUILD_TESTING})
set(kit "${CMAKE_CURRENT_SOURCE_DIR}/third_party/MN1Kit")
if(WIN32 OR MN1_BUILD_TESTS)
  add_subdirectory(third_party/MN1Kit)
endif()

if(WIN32)
  enable_language(C RC)
  set(vendor "${kit}/runtime/vendor")
  add_executable(OrbitPop WIN32 orbit.rc main.cpp avatar.cpp image.cpp "${vendor}/glad/src/gl.c")
  target_compile_features(OrbitPop PRIVATE cxx_std_17)
  target_compile_definitions(OrbitPop PRIVATE
    NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_include_directories(OrbitPop PRIVATE
    third_party "${vendor}" "${vendor}/glad/include")
  target_link_libraries(OrbitPop PRIVATE
    mn1::opengl shell32 winmm xinput9_1_0 gdi32 opengl32 user32)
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
  install(FILES "$<TARGET_PROPERTY:mn1_opengl,MN1_LOADER>" DESTINATION .)
  install(DIRECTORY assets avatars licenses "${kit}/runtime/licenses" DESTINATION .)
  install(FILES README.md DESTINATION . OPTIONAL)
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
  orbit_test(game_test tests/game_test.cpp)
  orbit_test(music_test tools/music_test.cpp)
endif()

option(ORBIT_EGL_TEST "Render stereo and UI tests on a headless Linux host" OFF)
if(ORBIT_EGL_TEST AND BUILD_TESTING)
  enable_language(C)
  find_path(EGL_HEADERS EGL/egl.h REQUIRED)
  find_library(EGL_LIB NAMES EGL libEGL.so.1 REQUIRED)
  set(vendor "${kit}/runtime/vendor")
  add_executable(orbit_preview tools/preview.cpp avatar.cpp image.cpp "${vendor}/glad/src/gl.c")
  target_compile_features(orbit_preview PRIVATE cxx_std_17)
  target_include_directories(orbit_preview PRIVATE
    . third_party "${kit}/include" "${vendor}" "${vendor}/glad/include" "${EGL_HEADERS}")
  target_link_libraries(orbit_preview PRIVATE "${EGL_LIB}")
  add_test(NAME stereo_render COMMAND orbit_preview)
  set_tests_properties(stereo_render PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    ENVIRONMENT "EGL_PLATFORM=surfaceless")
endif()
