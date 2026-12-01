#include "pet_view.h"
#include "pet_icons.h"

#include <algorithm>
#include <cstdio>

#include <LovyanGFX.hpp>

namespace {
using namespace pet;
constexpr std::uint32_t kInk = 0x19221b;
constexpr std::uint32_t kPaper = 0xfffdf7;
constexpr std::uint32_t kLine = 0xd4dcc7;
constexpr std::uint32_t kLime = 0xccf45a;
constexpr std::uint32_t kNight = 0x243029;

struct Image {
    const std::uint8_t* data;
    std::size_t size;
};

template <std::size_t Size>
constexpr Image image(const std::uint8_t (&data)[Size])
{
    return {data, Size};
}

void icon(lgfx::LGFX_Sprite& canvas, Image resource, int x, int y, int edge)
{
    const auto scale = static_cast<float>(edge) / 72;
    canvas.drawPng(resource.data, resource.size, x, y, 0, 0, 0, 0, scale, scale);
}

void text(lgfx::LGFX_Sprite& canvas, const char* label, int x, int y, float size = 1, std::uint32_t color = kInk)
{
    canvas.setTextColor(color);
    canvas.setTextSize(size);
    canvas.drawString(label, x, y);
}

void button(lgfx::LGFX_Sprite& canvas, Rect rect, const char* label, bool primary = false,
            Image art = {nullptr, 0}, bool missed = false)
{
    canvas.fillRoundRect(rect.x, rect.y, rect.width, rect.height, 20, missed ? 0xffe5c8 : primary ? kLime : kPaper);
    canvas.drawRoundRect(rect.x, rect.y, rect.width, rect.height, 20, kLine);
    const int center = rect.x + rect.width / 2;
    if (art.data) {
        icon(canvas, art, center - 15, rect.y + 6, 30);
        text(canvas, label, center, rect.y + 50, 1.13f);
    } else {
        text(canvas, label, center, rect.y + rect.height / 2, 1.32f);
    }
}

Image fallback(Mood mood)
{
    static constexpr std::array<Image, MoodCount> images{{
        image(icons::neutral), image(icons::smile), image(icons::smile), image(icons::confused),
        image(icons::sleepy), image(icons::surprised), image(icons::thinking), image(icons::shy),
        image(icons::laugh), image(icons::wink), image(icons::angry), image(icons::crying),
        image(icons::sad), image(icons::confused), image(icons::sweat), image(icons::party),
        image(icons::cool), image(icons::pleading), image(icons::kiss), image(icons::dizzy),
        image(icons::thinking), image(icons::sad), image(icons::dizzy)
    }};
    return images[mood];
}

Image need_icon(Cue cue)
{
    switch (cue) {
    case Cue::Food: return image(icons::plate);
    case Cue::Sad: return image(icons::crying);
    case Cue::Toilet: return image(icons::toilet);
    case Cue::Tired: return image(icons::sleep);
    case Cue::LowBattery: return image(icons::low_battery);
    default: return {nullptr, 0};
    }
}

constexpr const char* kGameNames[]{"追星星", "找饼干", "表情配对", "拍节奏"};

void draw_game_picker(lgfx::LGFX_Sprite& canvas)
{
    constexpr std::array icons_for_game{
        image(icons::star), image(icons::cookie), image(icons::smile), image(icons::sparkles),
    };
    text(canvas, "选个游戏", 233, 102, 1.6f);
    for (unsigned i = 0; i < kGameSelection.size(); ++i) {
        button(canvas, kGameSelection[i], kGameNames[i], false, icons_for_game[i]);
    }
    button(canvas, kBackButton, "返回");
}

Rect avatar_position(Scene scene)
{
    switch (scene) {
    case Scene::Care: return {156, 55, 154, 154};
    case Scene::Choose:
    case Scene::Finish: return {143, 55, 180, 180};
    case Scene::Play: return kGameAvatar;
    case Scene::Meal: return {80, 56, 306, 306};
    case Scene::Toilet: return {61, 92, 232, 232};
    case Scene::Sleep: return {83, 93, 300, 300};
    default: return {80, 83, 306, 306};
    }
}

void stat(lgfx::LGFX_Sprite& canvas, Rect rect, const char* label,
          const char* const (&levels)[3], int value, bool high_is_urgent, Image art)
{
    const int level = band(value);
    const bool urgent = high_is_urgent ? level == 2 : level == 0;
    canvas.fillRoundRect(rect.x, rect.y, rect.width, rect.height, 15, kPaper);
    canvas.drawRoundRect(rect.x, rect.y, rect.width, rect.height, 15, kLine);
    text(canvas, label, rect.x + 43, rect.y + 18);
    char number[4];
    std::snprintf(number, sizeof number, "%u", static_cast<unsigned>(value) % 101);
    text(canvas, number, rect.x + rect.width - 22, rect.y + 18, 1.05f);
    icon(canvas, art, rect.x + 10, rect.y + 33, 20);
    text(canvas, levels[level], rect.x + 69, rect.y + 43, .95f, 0x43533c);
    const int track = rect.width - 20;
    canvas.fillRoundRect(rect.x + 10, rect.y + 60, track, 5, 2, 0xe4e9da);
    const int width = track * value / 100;
    if (width > 0) canvas.fillRect(rect.x + 10, rect.y + 60, width, 5, urgent ? 0xb2672b : 0x6a9032);
}

void draw_status(lgfx::LGFX_Sprite& canvas, const Care& care)
{
    constexpr const char* hunger[]{"吃饱了", "有点饿", "很饿"};
    constexpr const char* happiness[]{"低落", "平静", "开心"};
    constexpr const char* toilet[]{"清爽", "想如厕", "很着急"};
    constexpr const char* energy[]{"很困", "稍累", "充足"};
    text(canvas, "Okou 的状态", 233, 82, 1.55f);
    stat(canvas, {79, 131, 147, 76}, "饥饿度", hunger, care.hunger, true, image(icons::cookie));
    stat(canvas, {240, 131, 147, 76}, "开心度", happiness, care.happiness, false, image(icons::smile));
    stat(canvas, {79, 222, 147, 76}, "排泄度", toilet, care.toilet, true, image(icons::toilet));
    stat(canvas, {240, 222, 147, 76}, "精力", energy, care.energy, false, image(icons::battery));
    button(canvas, kBackButton, "返回");
}

void draw_home(lgfx::LGFX_Sprite& canvas, const Pet& state, Expression expression, std::uint64_t now)
{
    button(canvas, kStatusButton, "状态");
    button(canvas, kCareButton, "照顾", true);
    if (expression.cue != Cue::None) {
        constexpr int shifts[] = {-8, 8, -6, 5, -3, 0};
        const auto phase = state.cue_shake_elapsed(now) / 70;
        const int x = 360 + (phase < std::size(shifts) ? shifts[phase] : 0);
        canvas.fillCircle(x, 159, 36, expression.urgent ? 0xffeed1 : kPaper);
        canvas.drawCircle(x, 159, 36, expression.urgent ? 0xddad78 : kLine);
        icon(canvas, need_icon(expression.cue), x - 23, 136, 46);
    } else if (state.petting(now)) {
        icon(canvas, image(icons::heart), 320, 140, 49);
    }
}

void draw_prompt(lgfx::LGFX_Sprite& canvas, const Pet& state)
{
    const auto phase = state.prompt_phase();
    const bool feedback = phase == PromptPhase::Feedback;
    if (state.game() == Game::Beat) {
        const char* label = phase == PromptPhase::Preview ? "1" : phase == PromptPhase::SecondBeat ? "2" : "拍手";
        button(canvas, kPromptButtons[1], label, phase == PromptPhase::Answer || state.prompt_correct(),
               {nullptr, 0}, feedback && !state.prompt_correct());
        text(canvas, feedback ? (state.prompt_correct() ? "+1 分" : state.early_beat() ? "拍早了" : "没跟上") :
             phase == PromptPhase::Answer ? "现在拍！" : "第三拍拍手", 233, 371);
        return;
    }

    constexpr const char* plates[]{"1", "2", "3"};
    constexpr const char* faces[]{"开心", "眨眼", "思考"};
    for (int i = 0; i < static_cast<int>(kPromptButtons.size()); ++i) {
        const bool right = i == state.prompt_target();
        const bool missed = feedback && !right && i == state.prompt_pick();
        if (state.game() == Game::Faces) {
            button(canvas, kPromptButtons[i], faces[i], feedback && right, fallback(kMatchMoods[i]), missed);
        } else {
            const bool show_cookie = right && (phase == PromptPhase::Preview || feedback);
            button(canvas, kPromptButtons[i], plates[i], feedback && right,
                   show_cookie ? image(icons::cookie) : image(icons::plate), missed);
        }
    }
    const char* label = state.game() == Game::Faces ? "选一样的表情" :
                        phase == PromptPhase::Preview ? "记住饼干的位置" : "饼干在哪个盘子？";
    text(canvas, feedback ? (state.prompt_correct() ? "+1 分" : "再试一次") : label, 233, 371);
}

void draw_game(lgfx::LGFX_Sprite& canvas, const Pet& state, std::uint64_t now)
{
    const auto remaining = kRoundDuration - std::min(state.elapsed(now), kRoundDuration);
    char title[20];
    std::snprintf(title, sizeof title, "%d 分", state.score());
    text(canvas, title, 122, 96, 1.25f);
    std::snprintf(title, sizeof title, "%u s", static_cast<unsigned>((remaining + 999) / 1000));
    text(canvas, title, 344, 96, 1.25f);
    canvas.fillRoundRect(150, 111, 166, 5, 2, 0xe4e9da);
    canvas.fillRect(150, 111, remaining * 166 / kRoundDuration, 5, 0x789e26);
    if (state.game() != Game::Stars) {
        draw_prompt(canvas, state);
    } else if (state.star_visible()) {
        const auto star = state.star();
        canvas.fillCircle(star.x, star.y, kStarRadius, kLime);
        icon(canvas, image(icons::star), star.x - 24, star.y - 24, 48);
    }
    button(canvas, kBackButton, "退出");
}
}

void draw_pet(lgfx::LGFX_Sprite& canvas, const pet::Pet& state, const AvatarClip& clip, std::uint64_t now)
{
    const auto scene = state.scene();
    const auto expression = state.expression(now);
    const bool dim = scene == Scene::Sleep;
    if (dim) canvas.fillSprite(kNight);
    else canvas.fillSprite(clip.background());

    canvas.setFont(&lgfx::fonts::efontCN_16);
    canvas.setTextDatum(lgfx::textdatum_t::middle_center);
    if (scene != Scene::Status && scene != Scene::Games) {
        auto rect = avatar_position(scene);
        if (scene == Scene::Play && state.game() != Game::Stars) rect = {168, 140, 130, 130};
        const auto offset = state.game_avatar_offset(now);
        rect.x += offset.x;
        rect.y += offset.y;
        if (clip.valid()) clip.draw(canvas, rect, dim);
        else {
            const int edge = rect.width * 2 / 3;
            icon(canvas, fallback(expression.mood), rect.x + (rect.width - edge) / 2,
                 rect.y + (rect.height - edge) / 2, edge);
        }
    }

    switch (scene) {
    case Scene::Home:
        draw_home(canvas, state, expression, now);
        break;
    case Scene::Status:
        draw_status(canvas, state.care());
        break;
    case Scene::Care:
        button(canvas, kCareButtons[0], "喂食", false, image(icons::cookie));
        button(canvas, kCareButtons[1], "玩耍", false, image(icons::controller));
        button(canvas, kCareButtons[2], "如厕", false, image(icons::toilet));
        button(canvas, kCareButtons[3], "睡觉", false, image(icons::moon));
        button(canvas, kBackButton, "返回");
        break;
    case Scene::Games:
        draw_game_picker(canvas);
        break;
    case Scene::Choose:
        text(canvas, kGameNames[static_cast<unsigned>(state.game())], 233, 264, 1.5f);
        button(canvas, kGameButtons[0], "一起玩", true);
        button(canvas, kGameButtons[1], "自己玩");
        button(canvas, kBackButton, "返回");
        break;
    case Scene::Meal: {
        const int progress = static_cast<int>(state.elapsed(now));
        const int edge = progress < 550 ? 86 : progress < 900 ? 62 : progress < 1250 ? 37 : 0;
        if (edge) {
            const int move = std::clamp(progress - 300, 0, 400);
            icon(canvas, image(icons::cookie), 260 - move * 45 / 400, 302 - move * 81 / 400, edge);
        }
        break;
    }
    case Scene::Toilet:
        icon(canvas, image(icons::toilet), 302, 252, 91);
        if (state.relieved(now)) icon(canvas, image(icons::sparkles), 300, 186, 67);
        text(canvas, state.relieved(now) ? "舒服多了" : "上厕所", 233, 360, 1.35f);
        break;
    case Scene::Sleep:
        icon(canvas, image(icons::sleep), 314, 136, 77);
        button(canvas, kBackButton, "叫醒");
        break;
    case Scene::Play:
        draw_game(canvas, state, now);
        break;
    case Scene::Finish: {
        char caption[30];
        std::snprintf(caption, sizeof caption, "得到 %d 分", state.score());
        text(canvas, caption, 233, 268, 1.62f);
        if (state.auto_game()) {
            text(canvas, "Okou 自己玩", 233, 318);
        } else if (state.game() == Game::Stars) {
            icon(canvas, image(icons::trophy), 147, 302, 34);
            std::snprintf(caption, sizeof caption, "最高分 %u", static_cast<unsigned>(state.care().best));
            text(canvas, caption, 247, 319);
        } else {
            text(canvas, kGameNames[static_cast<unsigned>(state.game())], 233, 318);
        }
        button(canvas, kBackButton, "回首页", true);
        break;
    }
    }
}
