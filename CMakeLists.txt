cmake_minimum_required(VERSION 3.16)

set(pack_file "${CMAKE_CURRENT_LIST_DIR}/main/avatar.pack")
# Track the optional file appearing and disappearing as well as its content.
file(GLOB pack_inputs CONFIGURE_DEPENDS "${pack_file}")
if(pack_inputs)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${pack_file}")
    file(SIZE "${pack_file}" pack_size)
    file(SHA256 "${pack_file}" pack_hash)
elseif(AVATAR_STAGE_ASSETS)
    message(FATAL_ERROR "Provide main/avatar.pack before building the asset installer.")
else()
    # Default to the asset pack already installed by the prior avatar app.
    set(pack_size 3965658)
    set(pack_hash "7a87f114c1d4e54fd432975fb617a6d6371936a22d5910780cde58a5ae3a702f")
endif()
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1, " pack_hash_bytes "${pack_hash}")
file(WRITE "${CMAKE_BINARY_DIR}/avatar-config/avatar_pack_meta.h"
    "#define AVATAR_PACK_SIZE ${pack_size}\n#define AVATAR_PACK_SHA256 ${pack_hash_bytes}\n")

include(FetchContent)
set(EH_AGENT_DIR "${CMAKE_BINARY_DIR}/eh_agent")
if(NOT EXISTS "${EH_AGENT_DIR}/CMakeLists.txt")
    FetchContent_Populate(eh_agent
        GIT_REPOSITORY https://github.com/esphub-ai/esphub-sdk.git
        GIT_TAG v9.1.0
        SOURCE_DIR "${EH_AGENT_DIR}")
endif()

set(EXTRA_COMPONENT_DIRS "${EH_AGENT_DIR}")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(okou-pet)
