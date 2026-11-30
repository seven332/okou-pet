#include <algorithm>
#include <atomic>
#include <cstdint>

#include "avatar_storage.h"
#include "pet_view.h"
#include "voice.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "eh_agent.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_touch_cst9217.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#include <LovyanGFX.hpp>

#if AVATAR_STAGE_ASSETS
extern const std::uint8_t avatar_start[] asm("_binary_avatar_pack_start");
extern const std::uint8_t avatar_end[] asm("_binary_avatar_pack_end");
#endif

namespace {
constexpr char kTag[] = "okou-pet";
constexpr int kScreenEdge = 466;
constexpr gpio_num_t kLcdReset = GPIO_NUM_1;
constexpr char kSaveKey[] = "care";
static_assert(static_cast<int>(pet::MoodCount) == AVATAR_MOOD_COUNT);

#if !AVATAR_STAGE_ASSETS
std::atomic<int> pending_voice{VOICE_NONE};
#endif

bool init_display(lgfx::LGFX_Device &display, lgfx::Panel_CO5300 &panel, lgfx::Bus_SPI &bus)
{
    auto spi = bus.config();
    spi.spi_host = SPI2_HOST;
    spi.freq_write = 20000000;
    spi.pin_sclk = 38;
    spi.pin_io0 = 4;
    spi.pin_io1 = 5;
    spi.pin_io2 = 6;
    spi.pin_io3 = 7;
    bus.config(spi);

    auto lcd = panel.config();
    lcd.pin_cs = 12;
    lcd.pin_rst = -1;  // The board reset sequence below drives GPIO1 directly.
    lcd.panel_width = kScreenEdge;
    lcd.panel_height = kScreenEdge;
    lcd.memory_width = kScreenEdge + 12;
    lcd.memory_height = kScreenEdge;
    lcd.offset_x = 6;
    lcd.readable = false;
    lcd.invert = false;
    panel.config(lcd);
    panel.setBus(&bus);
    display.setPanel(&panel);

    // Waveshare's 1.75C example holds reset low for 200 ms and waits
    // another 200 ms after release. The ESP32 can restart with the panel powered.
    ESP_ERROR_CHECK(gpio_set_level(kLcdReset, 1));
    ESP_ERROR_CHECK(gpio_set_direction(kLcdReset, GPIO_MODE_OUTPUT));
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_ERROR_CHECK(gpio_set_level(kLcdReset, 0));
    vTaskDelay(pdMS_TO_TICKS(200));
    ESP_ERROR_CHECK(gpio_set_level(kLcdReset, 1));
    vTaskDelay(pdMS_TO_TICKS(200));
    if (!display.init_without_reset()) {
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(120));
    display.setBrightness(110);
    display.setSwapBytes(true);
    display.fillScreen(lgfx::color565(0xf8, 0xf5, 0xf3));
    return true;
}

i2c_master_bus_handle_t init_bus()
{
    i2c_master_bus_config_t config{};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = GPIO_NUM_15;
    config.scl_io_num = GPIO_NUM_14;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = true;
    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_new_master_bus(&config, &bus) != ESP_OK) {
        ESP_LOGE(kTag, "Could not start the shared I2C bus");
        return nullptr;
    }
    return bus;
}

esp_lcd_touch_handle_t init_touch(i2c_master_bus_handle_t bus)
{
    if (!bus) return nullptr;
    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
    io_config.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t io = nullptr;
    if (esp_lcd_new_panel_io_i2c(bus, &io_config, &io) != ESP_OK) return nullptr;

    esp_lcd_touch_config_t config{};
    config.x_max = kScreenEdge;
    config.y_max = kScreenEdge;
    config.rst_gpio_num = GPIO_NUM_2;
    config.int_gpio_num = GPIO_NUM_11;
    config.levels.reset = 0;
    config.levels.interrupt = 0;
    esp_lcd_touch_handle_t touch = nullptr;
    if (esp_lcd_touch_new_i2c_cst9217(io, &config, &touch) != ESP_OK) {
        esp_lcd_panel_io_del(io);
        return nullptr;
    }
    return touch;
}

pet::Action read_touch(esp_lcd_touch_handle_t touch, const pet::Pet& state, bool& held)
{
    if (!touch || esp_lcd_touch_read_data(touch) != ESP_OK) return pet::Action::None;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t count = 0;
    const bool down = esp_lcd_touch_get_coordinates(touch, &x, &y, nullptr, &count, 1) && count != 0;
    const bool tapped = down && !held;
    held = down;
    return tapped ? state.hit({x, y}) : pet::Action::None;
}

pet::Care load_care(nvs_handle_t store)
{
    pet::Care care;
    pet::SaveData data;
    std::size_t size = data.size();
    if (store && nvs_get_blob(store, kSaveKey, data.data(), &size) == ESP_OK && size == data.size()) {
        pet::decode(data, care);
    }
    return care;
}

bool store_care(nvs_handle_t store, const pet::Care& care)
{
    const auto data = pet::encode(care);
    return nvs_set_blob(store, kSaveKey, data.data(), data.size()) == ESP_OK && nvs_commit(store) == ESP_OK;
}

#if !AVATAR_STAGE_ASSETS
void handle_voice(pet::Pet& state, std::uint64_t now, std::uint32_t entropy)
{
    using pet::Action;
    const int command = pending_voice.exchange(VOICE_NONE, std::memory_order_relaxed);
    if (command >= AVATAR_RANDOM && command < AVATAR_MOOD_COUNT) {
        state.hear(command, now);
        return;
    }
    constexpr std::array actions{
        Action::Feed, Action::Game, Action::Toilet, Action::Sleep, Action::Status, Action::Care,
        Action::Back, Action::Wake, Action::Manual, Action::Auto, Action::Pet,
    };
    static_assert(actions.size() == VOICE_NONE - VOICE_FEED);
    if (command >= VOICE_FEED && command < VOICE_NONE) state.hear(actions[command - VOICE_FEED], now, entropy);
}
#endif
}  // namespace

extern "C" void app_main()
{
    const auto agent = eh_agent_start();
    if (agent == ESP_OK) {
        const auto wifi = eh_manage_wifi();
        if (wifi != ESP_OK) ESP_LOGW(kTag, "Wi-Fi service unavailable: %s", esp_err_to_name(wifi));
    } else {
        ESP_LOGW(kTag, "EspHub unavailable: %s", esp_err_to_name(agent));
    }

    static lgfx::LGFX_Device display;
    static lgfx::Panel_CO5300 panel;
    static lgfx::Bus_SPI spi;
    if (!init_display(display, panel, spi)) {
        ESP_LOGE(kTag, "CO5300 initialization failed");
        return;
    }

    lgfx::LGFX_Sprite canvas(&display);
    canvas.setPsram(true);
    canvas.setColorDepth(16);
    if (!canvas.createSprite(kScreenEdge, kScreenEdge)) {
        ESP_LOGE(kTag, "Could not allocate the RGB565 scene canvas in PSRAM");
        return;
    }
    canvas.setSwapBytes(true);

    const auto bus = init_bus();
    const auto touch = init_touch(bus);
    if (!touch) ESP_LOGW(kTag, "CST9217 touch unavailable");

    AvatarClip clip;
#if AVATAR_STAGE_ASSETS
    const auto pack_size = static_cast<std::size_t>(avatar_end - avatar_start);
    bool valid = clip.open(nullptr, avatar_start, pack_size);
    for (int mood = 0; valid && mood < pet::MoodCount; ++mood) {
        valid = clip.verify_track(static_cast<pet::Mood>(mood));
        vTaskDelay(1);
    }
    const bool stored = valid && avatar_store_assets(avatar_start, pack_size);
#else
    std::size_t pack_size = 0;
    auto* file = avatar_open_assets(&pack_size);
    clip.open(file, nullptr, pack_size);
    if (bus) {
        avatar_voice_start(bus, [](int command) { pending_voice.store(command, std::memory_order_relaxed); });
    }
#endif
    if (!clip.valid()) ESP_LOGW(kTag, "Using the bundled emoji avatar");

    nvs_handle_t save = 0;
    if (nvs_open("okou_pet", NVS_READWRITE, &save) != ESP_OK) {
        ESP_LOGW(kTag, "Care storage unavailable");
    }
    auto saved_care = load_care(save);
    pet::Pet state(saved_care, esp_timer_get_time() / 1000);
    bool held = false;
    bool reported = false;
    bool sleeping = false;
#if !AVATAR_STAGE_ASSETS
    bool listening = true;
#endif
    unsigned drawn_revision = 0;
    int drawn_mood = -1;
    std::int64_t next_frame = 0;
    std::uint64_t next_touch = 0;
    std::uint64_t next_paint = 0;
    std::uint64_t next_save = 0;
    std::uint64_t next_still_pose = 0;
    bool shook = false;

    for (;;) {
        const auto micros = esp_timer_get_time();
        const auto now = static_cast<std::uint64_t>(micros / 1000);
        const auto random = esp_random();
        state.tick(now, random);
        if (now >= next_touch) {
            next_touch = now + 20;
            state.act(read_touch(touch, state, held), now, random);
        }
#if !AVATAR_STAGE_ASSETS
        handle_voice(state, now, random);
        const bool enabled = state.voice_enabled();
        if (listening != enabled) {
            listening = enabled;
            avatar_voice_set_enabled(listening);
            if (!listening) pending_voice.store(VOICE_NONE, std::memory_order_relaxed);
        }
#endif

        const bool dim = state.scene() == pet::Scene::Sleep;
        if (sleeping != dim) {
            sleeping = dim;
            display.setBrightness(dim ? 20 : 110);
        }
        if (save && !(saved_care == state.care()) && now >= next_save) {
            if (store_care(save, state.care())) {
                saved_care = state.care();
                next_save = now + 350;
            } else {
                next_save = now + 5000;
                ESP_LOGW(kTag, "Could not save care state");
            }
        }

        if (state.rotates()) {
            if ((clip.valid() && micros >= next_frame && clip.at_end()) ||
                (!clip.valid() && now >= next_still_pose)) {
                state.next_automatic_pose(random);
                next_still_pose = now + 5500;
            }
        } else {
            next_still_pose = now + 5500;
        }

        const auto mood = state.expression(now).mood;
        const bool changed = drawn_mood != mood;
        const bool frame_due = clip.valid() && state.scene() != pet::Scene::Status &&
                               (changed || micros >= next_frame);
        if (frame_due) {
            clip.advance(mood);
            next_frame = changed ? micros + clip.interval_us() :
                std::max(next_frame + clip.interval_us(), micros + 1000);
        }
        const bool shaking = state.cue_shake_elapsed(now) < 420;
        const bool has_timer = state.scene() == pet::Scene::Meal || state.scene() == pet::Scene::Toilet ||
                               state.scene() == pet::Scene::Play || shaking || shook;
        if (changed || state.revision() != drawn_revision || frame_due || (has_timer && now >= next_paint)) {
            draw_pet(canvas, state, clip, now);
            // CO5300 requires an even X offset and transfer width.
            canvas.pushSprite(0, 0);
            drawn_revision = state.revision();
            drawn_mood = mood;
            next_paint = now + 50;
            shook = shaking;
        }
        if (!reported && eh_connected()) {
            eh_event("avatar.playback", clip.valid() ? R"({"state":"running"})" : R"({"state":"emoji"})");
#if AVATAR_STAGE_ASSETS
            eh_event("avatar.assets", stored ? R"({"state":"ready"})" : R"({"state":"error"})");
#endif
            reported = true;
        }
        vTaskDelay(1);
    }
}
