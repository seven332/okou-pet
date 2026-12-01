#include <algorithm>
#include <atomic>
#include <cstdint>
#include <ctime>

#include "avatar_storage.h"
#include "pet_view.h"
#include "voice.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "eh_agent.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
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
constexpr char kSaveKey[] = "care_time";
constexpr std::time_t kEarliestUtc = 1704067200;  // 2024-01-01 UTC.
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

i2c_master_dev_handle_t init_touch(i2c_master_bus_handle_t bus)
{
    if (!bus) return nullptr;
    constexpr auto reset = GPIO_NUM_2;
    if (gpio_set_level(reset, 0) != ESP_OK || gpio_set_direction(reset, GPIO_MODE_OUTPUT) != ESP_OK) return nullptr;
    vTaskDelay(pdMS_TO_TICKS(10));
    if (gpio_set_level(reset, 1) != ESP_OK) return nullptr;
    vTaskDelay(pdMS_TO_TICKS(50));

    i2c_device_config_t config{};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = 0x5a;
    config.scl_speed_hz = 100000;
    i2c_master_dev_handle_t touch = nullptr;
    if (i2c_master_bus_add_device(bus, &config, &touch) != ESP_OK) return nullptr;
    const std::uint8_t normal_mode[] = {0xd1, 0x09};
    if (i2c_master_transmit(touch, normal_mode, sizeof(normal_mode), 20) != ESP_OK) {
        i2c_master_bus_rm_device(touch);
        return nullptr;
    }
    return touch;
}

pet::Action read_touch(i2c_master_dev_handle_t touch, const pet::Pet& state, bool& held)
{
    if (!touch) return pet::Action::None;
    constexpr std::uint8_t report_register[] = {0xd0, 0x00};
    constexpr std::uint8_t ack[] = {0xd0, 0x00, 0xab};
    std::uint8_t report[15];
    // The board's CST9217 protocol requires an ACK write after reading a report.
    if (i2c_master_transmit_receive(touch, report_register, sizeof(report_register), report, sizeof(report), 20) != ESP_OK ||
        i2c_master_transmit(touch, ack, sizeof(ack), 20) != ESP_OK) {
        return pet::Action::None;
    }
    const bool down = report[6] == 0xab && (report[5] & 0x7f) != 0 && (report[0] & 0x0f) == 0x06;
    const bool tapped = down && !held;
    held = down;
    if (!tapped) return pet::Action::None;

    // Waveshare's rotation-zero example mirrors both touch axes.
    const int x = (report[1] << 4) | (report[3] >> 4);
    const int y = (report[2] << 4) | (report[3] & 0x0f);
    return state.hit({kScreenEdge - 1 - x, kScreenEdge - 1 - y});
}

pet::CareRecord load_care(nvs_handle_t store)
{
    pet::CareRecord record;
    if (!store) return record;
    for (const char* key : {kSaveKey, "care"}) {
        pet::SaveData data;
        std::size_t size = data.size();
        if (nvs_get_blob(store, key, data.data(), &size) == ESP_OK && pet::decode(data.data(), size, record)) {
            return record;
        }
    }
    return record;
}

bool store_care(nvs_handle_t store, const pet::CareRecord& care)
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
        Action::SelectStars, Action::SelectCookie, Action::SelectFaces, Action::SelectBeat,
        Action::Home,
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
        const esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        const auto clock = esp_netif_sntp_init(&config);
        if (clock != ESP_OK) ESP_LOGW(kTag, "SNTP unavailable: %s", esp_err_to_name(clock));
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
    const auto restored_care = load_care(save);
    pet::Pet state(restored_care, esp_timer_get_time() / 1000);
    auto saved_care = state.care();
    bool saved_sleep = restored_care.sleep_seconds != pet::kAwake;
    bool saved_utc = restored_care.utc_seconds != 0;
    bool clock_ready = false;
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
    std::uint64_t next_clock = 0;
    std::uint64_t next_still_pose = 0;
    bool shook = false;

    for (;;) {
        const auto micros = esp_timer_get_time();
        const auto now = static_cast<std::uint64_t>(micros / 1000);
        const auto random = esp_random();
        if (!clock_ready && now >= next_clock) {
            next_clock = now + 1000;
            const auto utc = std::time(nullptr);
            if (utc >= kEarliestUtc) {
                state.sync_time(static_cast<std::uint64_t>(utc), now);
                clock_ready = !state.awaiting_time();
            }
        }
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
        const bool has_utc = state.record().utc_seconds != 0;
        if (save && !state.awaiting_time() && now >= next_save &&
            (!(saved_care == state.care()) || saved_sleep != dim || saved_utc != has_utc)) {
            if (store_care(save, state.record())) {
                saved_care = state.care();
                saved_sleep = dim;
                saved_utc = has_utc;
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
                               state.scene() != pet::Scene::Games &&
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
