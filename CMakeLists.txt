# WWE SmackDown! Here Comes the Pain (PlayStation 2), statically recompiled
# Windows: HCTP.exe + HCTP.dll via PS2-ELFRecomp/cmake/Ps2Recomp.cmake

cmake_minimum_required(VERSION 3.25)
project(hctp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Locate the PS2-ELFRecomp SDK: sdk/ here or a checkout beside this repository
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/Ps2Recomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../PS2-ELFRecomp/cmake/Ps2Recomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../PS2-ELFRecomp)
else()
    message(FATAL_ERROR "PS2-ELFRecomp SDK not found in sdk/ or ../PS2-ELFRecomp")
endif()
include(${SDK}/cmake/Ps2Recomp.cmake)

file(GLOB PS2_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER PS2_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# Partition count as config/game.toml sets it
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 64)
endif()

add_elf_image(HCTP SLUS_207.87 game.toml ${GAME_PARTITIONS} game)
