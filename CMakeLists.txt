cmake_minimum_required(VERSION 3.20)
project(dancing_ninja LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 3.2 CONFIG REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(Freetype REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
  libavformat libavcodec libavfilter libavutil libswresample libswscale)

find_program(CARGO_EXECUTABLE cargo REQUIRED)
set(parity_source "${CMAKE_CURRENT_SOURCE_DIR}/src/step_parity_bridge")
set(parity_target "${CMAKE_CURRENT_BINARY_DIR}/step-parity")
set(parity_library "${parity_target}/release/${CMAKE_STATIC_LIBRARY_PREFIX}dancing_ninja_step_parity${CMAKE_STATIC_LIBRARY_SUFFIX}")
add_custom_command(
  OUTPUT "${parity_library}"
  COMMAND "${CARGO_EXECUTABLE}" build --release --locked
    --manifest-path "${parity_source}/Cargo.toml" --target-dir "${parity_target}"
  DEPENDS "${parity_source}/Cargo.toml" "${parity_source}/Cargo.lock" "${parity_source}/src/lib.rs"
  VERBATIM)
add_custom_target(dancing_ninja_step_parity_build DEPENDS "${parity_library}")
add_library(dancing_ninja_step_parity STATIC IMPORTED)
set_target_properties(dancing_ninja_step_parity PROPERTIES IMPORTED_LOCATION "${parity_library}")
add_dependencies(dancing_ninja_step_parity dancing_ninja_step_parity_build)

add_library(dancing_ninja_core
  src/chart.cpp src/judge.cpp src/calibration.cpp src/session.cpp src/grades.cpp
  src/learning.cpp src/replay.cpp src/footwork.cpp)
target_include_directories(dancing_ninja_core PUBLIC src)
target_link_libraries(dancing_ninja_core PRIVATE SQLite::SQLite3 dancing_ninja_step_parity Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
  target_link_libraries(dancing_ninja_core PRIVATE advapi32 bcrypt ntdll synchronization userenv ws2_32)
endif()

add_executable(dancing-ninja src/main.cpp src/media.cpp src/pads.cpp src/arrows.cpp src/ui_font.cpp)
target_link_libraries(dancing-ninja PRIVATE dancing_ninja_core SDL3::SDL3 PkgConfig::FFMPEG Threads::Threads Freetype::Freetype)

add_custom_target(dancing_ninja_assets
  COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:dancing-ninja>/noteskins/Peters-Note"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/noteskins" "$<TARGET_FILE_DIR:dancing-ninja>/noteskins"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui" "$<TARGET_FILE_DIR:dancing-ninja>/ui"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lessons" "$<TARGET_FILE_DIR:dancing-ninja>/lessons"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/app/dancing-ninja-logo.png" "$<TARGET_FILE_DIR:dancing-ninja>/ui"
  VERBATIM)
add_dependencies(dancing-ninja dancing_ninja_assets)

install(TARGETS dancing-ninja RUNTIME DESTINATION .)
install(DIRECTORY assets/noteskins assets/ui assets/lessons DESTINATION .)
install(FILES assets/app/dancing-ninja-logo.png DESTINATION ui)
install(FILES LICENSE THIRD_PARTY_LICENSES.txt DESTINATION .)

if(APPLE)
  set(app_source "${CMAKE_CURRENT_SOURCE_DIR}/assets/app")
  set(app_contents "${CMAKE_CURRENT_BINARY_DIR}/Dancing Ninja.app/Contents")
  add_custom_target(dancing_ninja_macos_app
    COMMAND ${CMAKE_COMMAND} -E make_directory "${app_contents}/MacOS" "${app_contents}/Resources"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:dancing-ninja>" "${app_contents}/MacOS/dancing-ninja.next"
    COMMAND ${CMAKE_COMMAND} -E rename "${app_contents}/MacOS/dancing-ninja.next" "${app_contents}/MacOS/dancing-ninja"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${app_source}/Info.plist" "${app_contents}/Info.plist"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${app_source}/dancing-ninja.icns" "${app_contents}/Resources/dancing-ninja.icns"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${app_contents}/Resources/LICENSE"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_LICENSES.txt" "${app_contents}/Resources/THIRD_PARTY_LICENSES.txt"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${app_contents}/Resources/noteskins/Peters-Note"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/noteskins" "${app_contents}/Resources/noteskins"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui" "${app_contents}/Resources/ui"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/lessons" "${app_contents}/Resources/lessons"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${app_source}/dancing-ninja-logo.png" "${app_contents}/Resources/ui"
    COMMAND codesign --force --sign - "${CMAKE_CURRENT_BINARY_DIR}/Dancing Ninja.app"
    DEPENDS dancing-ninja
    VERBATIM)
elseif(WIN32)
  enable_language(RC)
  target_sources(dancing-ninja PRIVATE assets/app/dancing-ninja.rc)
  target_include_directories(dancing-ninja PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets/app")
  set_property(SOURCE assets/app/dancing-ninja.rc APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/app/dancing-ninja.ico")
endif()

foreach(target dancing_ninja_core dancing-ninja)
  if(MSVC)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/utf-8>")
  else()
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
  endif()
endforeach()

include(CTest)
if(BUILD_TESTING)
  add_executable(dancing_ninja_core_test tests/core.cpp)
  target_link_libraries(dancing_ninja_core_test PRIVATE dancing_ninja_core SQLite::SQLite3)
  add_test(NAME dancing_ninja_core COMMAND dancing_ninja_core_test)
endif()

