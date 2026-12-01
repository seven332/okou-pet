set(sources main.cpp avatar_storage.c avatar_clip.cpp pet.cpp pet_view.cpp)
set(requirements eh_agent driver esp_netif esp_timer esp_hw_support mbedtls esp_partition nvs_flash)
if(AVATAR_STAGE_ASSETS)
    set(payload avatar.pack)
else()
    list(APPEND sources voice.c)
    set(payload voice_model.bin)
endif()

set(generated "${CMAKE_BINARY_DIR}/avatar-config")
idf_component_register(SRCS ${sources} REQUIRES ${requirements}
    PRIV_INCLUDE_DIRS "${generated}" EMBED_FILES "${payload}")
if(AVATAR_STAGE_ASSETS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AVATAR_STAGE_ASSETS=1)
endif()

file(GLOB bundled_icons CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/icons/*.png")
set(icon_tool "${CMAKE_CURRENT_LIST_DIR}/../tools/pack_icons.py")
add_custom_command(OUTPUT "${generated}/pet_icons.h"
    COMMAND "${PYTHON}" "${icon_tool}" "${CMAKE_CURRENT_LIST_DIR}/icons" "${generated}/pet_icons.h"
    DEPENDS "${icon_tool}" ${bundled_icons}
    VERBATIM)
add_custom_target(okou_pet_icons DEPENDS "${generated}/pet_icons.h")
add_dependencies(${COMPONENT_LIB} okou_pet_icons)
