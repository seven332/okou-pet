#pragma once

#include "avatar_clip.h"

void draw_pet(lgfx::LGFX_Sprite& canvas, const pet::Pet& state, const AvatarClip& clip, std::uint64_t now);
