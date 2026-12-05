#
# This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
#
# This file is free software; as a special exception the author gives
# unlimited permission to copy and/or distribute it, with or without
# modifications, as long as this notice is preserved.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY, to the extent permitted by law; without even the
# implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
#

CU_RUN_HOOK(BEFORE_GAME_LIBRARY)

CollectSourceFiles(
  ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE_SOURCES
  # Exclude
  ${CMAKE_CURRENT_SOURCE_DIR}/PrecompiledHeaders)

if (USE_COREPCH)
  set(PRIVATE_PCH_HEADER PrecompiledHeaders/gamePCH.h)
endif ()

# Group sources
GroupSources(${CMAKE_CURRENT_SOURCE_DIR})

add_library(game-interface INTERFACE)

CollectIncludeDirectories(
  ${CMAKE_CURRENT_SOURCE_DIR}
  PUBLIC_INCLUDES
  # Exclude
  ${CMAKE_CURRENT_SOURCE_DIR}/PrecompiledHeaders)

target_include_directories(game-interface
  INTERFACE
    ${PUBLIC_INCLUDES})

target_link_libraries(game-interface
  INTERFACE
    shared)

add_library(game STATIC
  ${PRIVATE_SOURCES})

add_dependencies(game revision.h)

target_include_directories(game
  PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(game
  PRIVATE
    acore-core-interface
  PUBLIC
    game-interface)

set_target_properties(game
  PROPERTIES
    FOLDER
      "server")

# Generate precompiled header
if (USE_COREPCH)
  add_cxx_pch(game ${PRIVATE_PCH_HEADER})
endif ()

# NikoCraft: -DNIKOCRAFT_ASAN=ON builds the bot code, battlegrounds, entities and groups with AddressSanitizer (MSVC),
# to find memory corruption at the bad write instead of where the heap notices it later. Only these files are
# instrumented (they skip the precompiled header); the rest of the server still gets ASAN's guarded allocator.
# Needs clang_rt.asan_dynamic-x86_64.dll next to worldserver.exe; set ASAN_OPTIONS=log_path=... for a report file.
option(NIKOCRAFT_ASAN "Build NikoCraft's bot, battleground and entity code with AddressSanitizer" OFF)
if (NIKOCRAFT_ASAN AND MSVC)
  file(GLOB_RECURSE NIKOCRAFT_ASAN_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/NpcBots/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Battlegrounds/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Entities/Unit/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Entities/Creature/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Entities/Object/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Entities/Item/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Entities/Player/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Groups/*.cpp)
  set_source_files_properties(${NIKOCRAFT_ASAN_SOURCES} PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
    COMPILE_OPTIONS "/fsanitize=address"
    COMPILE_DEFINITIONS "_DISABLE_VECTOR_ANNOTATION;_DISABLE_STRING_ANNOTATION")
  list(LENGTH NIKOCRAFT_ASAN_SOURCES NIKOCRAFT_ASAN_COUNT)
  message(STATUS "NikoCraft: AddressSanitizer on ${NIKOCRAFT_ASAN_COUNT} game sources")
endif ()

CU_RUN_HOOK(AFTER_GAME_LIBRARY)
