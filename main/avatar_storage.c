#include "avatar_storage.h"
#include "avatar_pack_meta.h"

#include <string.h>

#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "mbedtls/sha256.h"

static const char *TAG = "avatar-assets";
static const char *PACK_PATH = "/okou-data/okou-avatar-v2.pack";
static const char *TEMP_PATH = "/okou-data/okou-avatar-v2.pack.tmp";
static const size_t PACK_SIZE = AVATAR_PACK_SIZE;
static const uint8_t PACK_SHA256[] = { AVATAR_PACK_SHA256 };
_Static_assert(sizeof PACK_SHA256 == 32, "Expected a SHA-256 digest");

static bool partition_is_blank(const esp_partition_t *partition)
{
    uint8_t block[4096];
    for (size_t offset = 0; offset < partition->size; offset += sizeof block) {
        size_t length = partition->size - offset;
        if (length > sizeof block) {
            length = sizeof block;
        }
        if (esp_partition_read_raw(partition, offset, block, length) != ESP_OK) {
            return false;
        }
        for (size_t i = 0; i < length; ++i) {
            if (block[i] != 0xff) {
                return false;
            }
        }
    }
    return true;
}

static bool mount_data(bool initialize_blank)
{
    static const esp_vfs_littlefs_conf_t config = {
        .base_path = "/okou-data",
        .partition_label = "data",
    };
    if (esp_littlefs_mounted("data")) {
        return true;
    }
    esp_err_t error = esp_vfs_littlefs_register(&config);
    if (error == ESP_OK) {
        return true;
    }
    if (!initialize_blank) {
        return false;
    }

    const esp_partition_t *partition =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "data");
    // Never format an existing filesystem, including an unmountable one.
    if (!partition || !partition_is_blank(partition)) {
        ESP_LOGE(TAG, "Data mount failed and partition is not completely empty");
        return false;
    }
    esp_vfs_littlefs_conf_t initialize = config;
    initialize.format_if_mount_failed = true;
    return esp_vfs_littlefs_register(&initialize) == ESP_OK;
}

static bool verify(FILE *file)
{
    uint8_t block[4096], digest[32];
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    int error = mbedtls_sha256_starts(&sha, 0);
    size_t total = 0;
    while (error == 0 && total < PACK_SIZE) {
        size_t want = PACK_SIZE - total;
        if (want > sizeof block) {
            want = sizeof block;
        }
        size_t read = fread(block, 1, want, file);
        if (read != want) {
            break;
        }
        total += read;
        error = mbedtls_sha256_update(&sha, block, read);
    }
    if (!error) {
        error = mbedtls_sha256_finish(&sha, digest);
    }
    mbedtls_sha256_free(&sha);
    return !error && total == PACK_SIZE && fgetc(file) == EOF && !ferror(file) &&
           memcmp(digest, PACK_SHA256, sizeof digest) == 0 && fseek(file, 0, SEEK_SET) == 0;
}

bool avatar_store_assets(const uint8_t *pack, size_t size)
{
    if (size != PACK_SIZE || !mount_data(true)) {
        return false;
    }
    FILE *file = fopen(PACK_PATH, "rb");
    if (file) {
        bool valid = verify(file);
        fclose(file);
        if (valid) {
            return true;
        }
    }

    file = fopen(TEMP_PATH, "wb+");
    if (!file) {
        return false;
    }
    bool valid = fwrite(pack, 1, size, file) == size &&
                 fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0 && verify(file);
    valid = fclose(file) == 0 && valid;
    if (!valid || rename(TEMP_PATH, PACK_PATH) != 0) {
        remove(TEMP_PATH);
        return false;
    }
    return true;
}

FILE *avatar_open_assets(size_t *size)
{
    if (!mount_data(false)) {
        return NULL;
    }
    FILE *file = fopen(PACK_PATH, "rb");
    if (file && !verify(file)) {
        fclose(file);
        file = NULL;
    }
    if (file) {
        *size = PACK_SIZE;
    }
    return file;
}
