cmake_minimum_required(VERSION 3.16)
project(TimesOfLore LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# TOL_BUNDLED_SDL: build SDL2 from source and link it in (the downloads: one file, no SDL to
# install). Otherwise the system's SDL2 with the headers in third_party/sdl2.
option(TOL_BUNDLED_SDL "Build SDL2 from source and link it statically" OFF)
# TOL_EMBED: carry port.pak and the soundfont inside the program (the downloads: one file).
option(TOL_EMBED "Carry port.pak and the soundfont inside the program" OFF)

add_library(tol_sdl2 INTERFACE)
if(TOL_BUNDLED_SDL AND NOT EMSCRIPTEN)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL2 URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz)
  FetchContent_MakeAvailable(SDL2)
  target_link_libraries(tol_sdl2 INTERFACE SDL2::SDL2-static)
  if(TARGET SDL2::SDL2main)
    target_link_libraries(tol_sdl2 INTERFACE SDL2::SDL2main)
  endif()
elseif(EMSCRIPTEN)
  target_compile_options(tol_sdl2 INTERFACE -sUSE_SDL=2)
  target_link_options(tol_sdl2 INTERFACE -sUSE_SDL=2)
else()
  find_library(SDL2_RUNTIME NAMES SDL2-2.0 SDL2 libSDL2-2.0.so.0 PATHS /usr/lib64 /usr/lib /usr/lib/x86_64-linux-gnu /usr/local/lib)
  if(NOT SDL2_RUNTIME)
    message(FATAL_ERROR "SDL2 runtime library not found")
  endif()
  target_include_directories(tol_sdl2 SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/third_party/sdl2)
  target_link_libraries(tol_sdl2 INTERFACE ${SDL2_RUNTIME})
endif()

set(TOL_SOURCES src/main.cpp src/music.cpp third_party/nuked-opl3/opl3.c)
if(NOT EMSCRIPTEN)
  list(APPEND TOL_SOURCES src/pickfolder.cpp)
endif()
if(TOL_EMBED)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(TOL_SF2 ${CMAKE_SOURCE_DIR}/soundfonts/tol-music.sf2)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/port.pak
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/pack_port.py ${CMAKE_BINARY_DIR}/port.pak
    DEPENDS ${CMAKE_SOURCE_DIR}/tools/pack_port.py ${CMAKE_SOURCE_DIR}/data/townsfolk.txt ${CMAKE_SOURCE_DIR}/data/cave.txt
            ${CMAKE_SOURCE_DIR}/data/cave.png ${CMAKE_SOURCE_DIR}/data/icon.png ${CMAKE_SOURCE_DIR}/data/release-mapedits.txt)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/embedded.cpp
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/embed.py ${CMAKE_BINARY_DIR}/embedded.cpp
            port.pak=${CMAKE_BINARY_DIR}/port.pak soundfonts/tol-music.sf2=${TOL_SF2}
    DEPENDS ${CMAKE_SOURCE_DIR}/tools/embed.py ${CMAKE_BINARY_DIR}/port.pak ${TOL_SF2})
  list(APPEND TOL_SOURCES ${CMAKE_BINARY_DIR}/embedded.cpp)
  set_source_files_properties(${CMAKE_BINARY_DIR}/embedded.cpp PROPERTIES COMPILE_OPTIONS "-O0")
endif()
if(WIN32)
  list(APPEND TOL_SOURCES src/win/icon.rc)
endif()
add_executable(times-of-lore ${TOL_SOURCES})
if(WIN32)
  set_target_properties(times-of-lore PROPERTIES WIN32_EXECUTABLE ON OUTPUT_NAME "TimesOfLoreLucid")
  target_link_libraries(times-of-lore PRIVATE ole32 uuid shell32)
  target_link_options(times-of-lore PRIVATE -static -static-libgcc -static-libstdc++)
endif()
if(TOL_BUNDLED_SDL AND UNIX AND NOT APPLE)
  target_link_options(times-of-lore PRIVATE -static-libgcc -static-libstdc++)
endif()
if(APPLE)
  set_target_properties(times-of-lore PROPERTIES MACOSX_BUNDLE ON OUTPUT_NAME "Times of Lore Lucid"
    MACOSX_BUNDLE_BUNDLE_NAME "Times of Lore Lucid" MACOSX_BUNDLE_GUI_IDENTIFIER "games.lucid.timesoflore"
    MACOSX_BUNDLE_ICON_FILE TimesOfLoreLucid.icns)
  if(EXISTS ${CMAKE_SOURCE_DIR}/src/mac/TimesOfLoreLucid.icns)
    target_sources(times-of-lore PRIVATE ${CMAKE_SOURCE_DIR}/src/mac/TimesOfLoreLucid.icns)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/src/mac/TimesOfLoreLucid.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  endif()
endif()
target_compile_definitions(times-of-lore PRIVATE TOL_EMBED=$<IF:$<BOOL:${TOL_EMBED}>,1,0>)
target_include_directories(times-of-lore PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(times-of-lore PRIVATE tol_sdl2)
if(NOT WIN32)
  target_link_libraries(times-of-lore PRIVATE m)
endif()
# Debug (F10: map editor, ghost, invincible, the hour): in builds for yourself. A release build
# (-DTOL_DEBUG=OFF, e.g. ./web/build.sh release) leaves it out of the game altogether.
option(TOL_DEBUG "Include the debug menu (map editor, cheats)" ON)
target_compile_definitions(times-of-lore PRIVATE TOL_DEBUG=$<IF:$<BOOL:${TOL_DEBUG}>,1,0>)
target_compile_options(times-of-lore PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-null-pointer-subtraction -Wno-unknown-warning-option)
if(CMAKE_BINARY_DIR STREQUAL "${CMAKE_SOURCE_DIR}/build")   # your own build: build/bin (run.sh)
  set_target_properties(times-of-lore PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/build/bin)
else()   # any other build goes beside its own build files, never over your own copy
  set_target_properties(times-of-lore PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

if(EMSCRIPTEN)
  set_target_properties(times-of-lore PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/web OUTPUT_NAME times-of-lore SUFFIX ".html")
  target_link_options(times-of-lore PRIVATE
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB -sSTACK_SIZE=1MB
    -sFORCE_FILESYSTEM=1 -lidbfs.js
    -sEXPORTED_RUNTIME_METHODS=callMain,FS,ccall
    -sEXPORTED_FUNCTIONS=_main,_tol_import
    -sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$stringToNewUTF8
    # Only the port's own files: the game's own are made in the player's browser from their copy
    # (web/shell.html asks for it; src/importer.inc reads it).
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/port.pak@/port.pak"
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/soundfonts/tol-music.sf2@/soundfonts/tol-music.sf2"
    "SHELL:--shell-file ${CMAKE_SOURCE_DIR}/web/shell.html")
  set_property(TARGET times-of-lore APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/web/shell.html)
endif()
