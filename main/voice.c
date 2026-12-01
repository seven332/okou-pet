#include "voice.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "eh_agent.h"
#include "esp_afe_sr_models.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "model_path.h"

extern const uint8_t speech_model[] asm("_binary_voice_model_bin_start");

static const char *TAG = "avatar-voice";
static const int SAMPLE_RATE = 16000;
static const int CHANNELS = 2;

// IDs 1–23 follow the avatar pack order. Keep their pronunciation
// distinct: the tone-free model cannot distinguish 哭哭 from 酷酷.
static const char *const COMMANDS[][3] = {
    {"fa dai", "fang kong", "dai yi xia"},
    {"kai xin", "gao xing", "zhen bang"},
    {"dian tou", "tong yi", "hao de"},
    {"yao tou", "ju jue", "bu yao"},
    {"kun kun", "hao kun", "xiang shui"},
    {"jing ya", "yi wai", "xia yi tiao"},
    {"si kao", "xiang yi xiang", "rang wo xiang xiang"},
    {"hai xiu", "bu hao yi si", "hen hai xiu"},
    {"da xiao", "ha ha ha", "xiao si le"},
    {"zha yan", "dan yan", "zha yi xia"},
    {"sheng qi", "fan si le", "wo sheng qi le"},
    {"da ku", "xiang ku", "lei ben"},
    {"wei qu", "shou wei qu", "xin li nan shou"},
    {"yi huo", "shen me", "zen me hui shi"},
    {"han yan", "liu han", "hao gan ga"},
    {"qing zhu", "gong xi", "tai hao le"},
    {"shua ku", "dai mo jing", "hao ku"},
    {"bai tuo", "qiu ni le", "bang bang wo"},
    {"qin qin", "fei wen", "mo mo da"},
    {"yun yun", "tou yun", "hao yun"},
    {"ren zhen", "zhuan xin", "ji zhong jing shen"},
    {"bao qian", "dui bu qi", "wo cuo le"},
    {"yun dao", "kuai yun le", "wo dao le"},
    {"sui ji", "sui ji bo fang", "zi dong lun bo"},    // Random playback
    {"wei shi", "chi fan", "chi bing gan"},            // Feed
    {"wan shua", "wan you xi", "qu wan ba"},          // Play
    {"shang ce suo", "qu ce suo", "ru ce"},            // Toilet
    {"shui jiao", "wan an", "qu shui ba"},             // Sleep
    {"zhuang tai", "kan zhuang tai", "cha kan zhuang tai"}, // Status
    {"zhao gu", "zhao gu cai dan", "yao zhao gu"},     // Care
    {"fan hui", "tui hui", "shang yi ye"},             // Back
    {"jiao xing", "xing xing", "qi chuang"},           // Wake
    {"yi qi wan", "wo lai wan", "wo men yi qi wan"},   // Player mode
    {"zi ji wan", "ni zi ji wan", "zi dong wan"},      // Automatic mode
    {"mo mo", "mo mo ni", "mo yi xia"},               // Pet
    {"zhui xing xing", "jie xing xing", "zhua xing xing"},
    {"zhao bing gan", "xun zhao bing gan", "cai bing gan"},
    {"biao qing pei dui", "cai biao qing", "pei biao qing"},
    {"pai jie zou", "pai shou you xi", "gen zhe pai"},
    {"hui shou ye", "dao shou ye", "qu shou ye"},
};
_Static_assert(sizeof COMMANDS / sizeof COMMANDS[0] == VOICE_NONE + 1, "Voice command count");
_Static_assert(sizeof COMMANDS / sizeof COMMANDS[0][0] <= ESP_MN_MAX_PHRASE_NUM, "Voice phrase capacity");
static const int COMMAND_COUNT = sizeof COMMANDS / sizeof COMMANDS[0];
static const size_t ALIASES_PER_COMMAND = sizeof COMMANDS[0] / sizeof COMMANDS[0][0];

static void (*set_command)(int);
static i2c_master_bus_handle_t shared_bus;
static atomic_bool enabled = true;
static esp_codec_dev_sample_info_t microphone_format(void)
{
    return (esp_codec_dev_sample_info_t) {.sample_rate = SAMPLE_RATE, .channel = CHANNELS, .bits_per_sample = 16};
}

static esp_codec_dev_handle_t init_mics(void)
{
    i2s_chan_handle_t rx = NULL;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    i2s_std_config_t i2s_config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIP_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = GPIO_NUM_16,
            .bclk = GPIO_NUM_9,
            .ws = GPIO_NUM_45,
            .dout = I2S_GPIO_UNUSED,
            .din = GPIO_NUM_10,
        },
    };
    if (i2s_new_channel(&channel, NULL, &rx) != ESP_OK) {
        return NULL;
    }
    if (i2s_channel_init_std_mode(rx, &i2s_config) != ESP_OK ||
        i2s_channel_enable(rx) != ESP_OK) {
        goto delete_channel;
    }

    audio_codec_i2c_cfg_t control = {
        .port = I2C_NUM_0, .addr = ES7210_CODEC_DEFAULT_ADDR, .bus_handle = shared_bus,
    };
    audio_codec_i2s_cfg_t data = { .port = I2S_NUM_1, .rx_handle = rx };
    const audio_codec_ctrl_if_t *control_if = audio_codec_new_i2c_ctrl(&control);
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&data);
    const audio_codec_if_t *mic_if = NULL;
    esp_codec_dev_handle_t mic = NULL;
    if (!control_if || !data_if) {
        goto delete_codec;
    }
    es7210_codec_cfg_t mic_config = {
        .ctrl_if = control_if,
        // SDOUT1 carries the onboard microphones on ADC1/2. ADC3 is the AEC reference.
        .mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2,
    };
    mic_if = es7210_codec_new(&mic_config);
    if (!mic_if) {
        goto delete_codec;
    }
    esp_codec_dev_cfg_t device_config = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN, .codec_if = mic_if, .data_if = data_if,
    };
    mic = esp_codec_dev_new(&device_config);
    esp_codec_dev_sample_info_t format = microphone_format();
    if (mic && esp_codec_dev_set_in_gain(mic, 24.0f) == ESP_CODEC_DEV_OK &&
        esp_codec_dev_open(mic, &format) == ESP_CODEC_DEV_OK) {
        return mic;
    }

delete_codec:
    esp_codec_dev_delete(mic);
    audio_codec_delete_codec_if(mic_if);
    audio_codec_delete_data_if(data_if);
    audio_codec_delete_ctrl_if(control_if);
    i2s_channel_disable(rx);
delete_channel:
    i2s_del_channel(rx);
    return NULL;
}

static model_iface_data_t *init_commands(const esp_mn_iface_t *model, const char *name)
{
    model_iface_data_t *instance = model->create(name, 3000);
    if (!instance) {
        return NULL;
    }
    bool ready = esp_mn_commands_alloc(model, instance) == ESP_OK;
    for (int id = 1; ready && id <= COMMAND_COUNT; ++id) {
        for (size_t alias = 0; ready && alias < ALIASES_PER_COMMAND; ++alias) {
            ready = esp_mn_commands_add(id, COMMANDS[id - 1][alias]) == ESP_OK;
        }
    }
    if (ready) {
        const esp_mn_error_t *errors = esp_mn_commands_update();
        ready = !errors || errors->num == 0;
    }
    if (!ready) {
        esp_mn_commands_free();
        model->destroy(instance);
        return NULL;
    }
    return instance;
}

static void recognize_frame(const esp_mn_iface_t *model, model_iface_data_t *instance,
                            int16_t *audio, int64_t *last_command)
{
    const esp_mn_state_t state = model->detect(instance, audio);
    if (state == ESP_MN_STATE_DETECTED) {
        const esp_mn_results_t *result = model->get_results(instance);
        const int64_t now = esp_timer_get_time();
        if (result && result->num > 0 && now - *last_command >= 800000) {
            const int id = result->command_id[0];
            if (id >= 1 && id <= COMMAND_COUNT) {
                const int command = id == AVATAR_MOOD_COUNT + 1 ? AVATAR_RANDOM :
                                    id <= AVATAR_MOOD_COUNT ? id - 1 : id - 2;
                if (atomic_load(&enabled)) set_command(command);
                *last_command = now;
                ESP_LOGD(TAG, "Recognized command %d", id);
            }
        }
    }
    if (state == ESP_MN_STATE_DETECTED || state == ESP_MN_STATE_TIMEOUT) {
        model->clean(instance);
    }
}

static void run_audio(esp_codec_dev_handle_t mic, const esp_afe_sr_iface_t *afe,
                      esp_afe_sr_data_t *frontend, const esp_mn_iface_t *model,
                      model_iface_data_t *instance, int16_t *audio, int16_t *frame,
                      int feed_samples, int command_samples)
{
    bool announced = false;
    bool paused = false;
    int frame_used = 0;
    int64_t last_command = -1000000;
    for (;;) {
        if (!atomic_load(&enabled)) {
            if (!paused) {
                esp_codec_dev_close(mic);
                afe->reset_buffer(frontend);
                model->clean(instance);
                frame_used = 0;
                paused = true;
            }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (paused) {
            esp_codec_dev_sample_info_t format = microphone_format();
            if (esp_codec_dev_open(mic, &format) != ESP_CODEC_DEV_OK) {
                esp_codec_dev_close(mic);
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
            paused = false;
        }
        if (esp_codec_dev_read(mic, audio, feed_samples * CHANNELS * sizeof(*audio)) != ESP_CODEC_DEV_OK) {
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        afe->feed(frontend, audio);
        for (const afe_fetch_result_t *out = afe->fetch_with_delay(frontend, 1);
             out && out->ret_value == ESP_OK && out->data && out->data_size > 0;
             out = afe->fetch_with_delay(frontend, 0)) {
            if (!announced && eh_connected()) {
                char event[80];
                snprintf(event, sizeof event, "{\"state\":\"listening\",\"commands\":%d,\"phrases\":%zu,\"afe\":true}",
                         COMMAND_COUNT, COMMAND_COUNT * ALIASES_PER_COMMAND);
                eh_event("avatar.voice", event);
                announced = true;
            }
            const int16_t *read = out->data;
            int remaining = out->data_size / sizeof(*read);
            while (remaining > 0) {
                int copy = command_samples - frame_used;
                if (copy > remaining) {
                    copy = remaining;
                }
                memcpy(frame + frame_used, read, copy * sizeof(*read));
                frame_used += copy;
                read += copy;
                remaining -= copy;
                if (frame_used == command_samples) {
                    recognize_frame(model, instance, frame, &last_command);
                    frame_used = 0;
                }
            }
        }
    }
}

static const char *listen(const esp_mn_iface_t *model, model_iface_data_t *instance,
                          srmodel_list_t *models)
{
    afe_config_t *config = afe_config_init("MM", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!config) {
        return "front_end";
    }
    config->aec_init = false;
    config->wakenet_init = false;
    config->agc_init = true;
    config->agc_mode = AFE_AGC_MODE_WEBRTC;
    config->se_init = true;
    config->vad_init = true;
    config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    config->afe_perferred_core = 1;
    const esp_afe_sr_iface_t *afe = esp_afe_handle_from_config(config);
    esp_afe_sr_data_t *frontend = afe ? afe->create_from_config(config) : NULL;
    afe_config_free(config);
    if (!frontend) {
        return "front_end";
    }

    const int feed_samples = afe->get_feed_chunksize(frontend);
    const int command_samples = model->get_samp_chunksize(instance);
    const char *failure = "frame_size";
    if (feed_samples > 0 && command_samples > 0 && afe->get_feed_channel_num(frontend) == CHANNELS) {
        int16_t *audio = malloc(feed_samples * CHANNELS * sizeof(*audio));
        int16_t *frame = malloc(command_samples * sizeof(*frame));
        failure = "memory";
        if (audio && frame) {
            esp_codec_dev_handle_t mic = init_mics();
            failure = "microphone";
            if (mic) {
                run_audio(mic, afe, frontend, model, instance, audio, frame, feed_samples, command_samples);
                esp_codec_dev_delete(mic);
            }
        }
        free(audio);
        free(frame);
    }
    afe->destroy(frontend);
    return failure;
}

static void voice_task(void *unused)
{
    (void)unused;
    const char *failure = "model";
    srmodel_list_t *models = srmodel_load(speech_model);
    char *name = models ? esp_srmodel_filter(models, "mn", "cn") : NULL;
    const esp_mn_iface_t *model = name ? esp_mn_handle_from_name(name) : NULL;
    model_iface_data_t *instance = model ? init_commands(model, name) : NULL;
    if (instance) {
        failure = listen(model, instance, models);
        esp_mn_commands_free();
        model->destroy(instance);
    }
    esp_srmodel_deinit(models);
    ESP_LOGE(TAG, "Could not start voice recognition: %s", failure);
    while (!eh_connected()) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    char event[64];
    snprintf(event, sizeof event, "{\"state\":\"error\",\"stage\":\"%s\"}", failure);
    eh_event("avatar.voice", event);
    vTaskDelete(NULL);
}

void avatar_voice_start(i2c_master_bus_handle_t bus, void (*on_command)(int))
{
    shared_bus = bus;
    set_command = on_command;
    if (xTaskCreatePinnedToCore(voice_task, "avatar-voice", 8192, NULL, 4, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "Could not start voice task");
    }
}

void avatar_voice_set_enabled(bool active)
{
    atomic_store(&enabled, active);
}
