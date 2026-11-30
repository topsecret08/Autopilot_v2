#include "hmi_data_store.h"

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "cJSON.h"

#include "hmi_storage.h"

static const char *TAG = "hmi_data_store";
static bool s_ready = false;
static hmi_controller_storage_t s_ctrl_storage = {0};

static int count_files(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char path[320];
        snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) n++;
    }
    closedir(d);
    return n;
}

esp_err_t hmi_data_store_refresh_manifest(void)
{
    if (!hmi_storage_sd_ready()) return ESP_ERR_INVALID_STATE;

    cJSON *root = cJSON_CreateObject();
    if (!root) return ESP_ERR_NO_MEM;
    cJSON_AddStringToObject(root, "schema", "hmi_data_manifest_v2");
    cJSON_AddNumberToObject(root, "schema_version", 2);
    cJSON_AddStringToObject(root, "storage_owner", "hmi_tf");
    cJSON_AddStringToObject(root, "service", "hmi_data_store");
    cJSON_AddBoolToObject(root, "controller_sd_enabled", false);
    cJSON_AddNumberToObject(root, "updated_ms", (double)(esp_timer_get_time() / 1000ULL));

    cJSON *dirs = cJSON_AddObjectToObject(root, "dirs");
    cJSON_AddStringToObject(dirs, "help", HMI_SD_MOUNT_POINT "/help");
    cJSON_AddStringToObject(dirs, "lessons", HMI_SD_MOUNT_POINT "/lessons");
    cJSON_AddStringToObject(dirs, "tests", HMI_SD_MOUNT_POINT "/tests");
    cJSON_AddStringToObject(dirs, "recipes", HMI_SD_MOUNT_POINT "/recipes");
    cJSON_AddStringToObject(dirs, "schemes", HMI_SD_MOUNT_POINT "/schemes");
    cJSON_AddStringToObject(dirs, "calc", HMI_SD_MOUNT_POINT "/calc");
    cJSON_AddStringToObject(dirs, "images", HMI_SD_MOUNT_POINT "/images");
    cJSON_AddStringToObject(dirs, "lang", HMI_SD_MOUNT_POINT "/lang");
    cJSON_AddStringToObject(dirs, "logs", HMI_SD_MOUNT_POINT "/logs");
    cJSON_AddStringToObject(dirs, "verify", HMI_SD_MOUNT_POINT "/verify");
    cJSON_AddStringToObject(dirs, "history", HMI_SD_MOUNT_POINT "/history");
    cJSON_AddStringToObject(dirs, "db", HMI_SD_MOUNT_POINT "/automatika.db");
    cJSON_AddStringToObject(dirs, "backups", HMI_SD_MOUNT_POINT "/history/backups");

    cJSON *counts = cJSON_AddObjectToObject(root, "counts");
    cJSON_AddNumberToObject(counts, "help", count_files(HMI_SD_MOUNT_POINT "/help"));
    cJSON_AddNumberToObject(counts, "lessons", count_files(HMI_SD_MOUNT_POINT "/lessons"));
    cJSON_AddNumberToObject(counts, "tests", count_files(HMI_SD_MOUNT_POINT "/tests"));
    cJSON_AddNumberToObject(counts, "recipes", count_files(HMI_SD_MOUNT_POINT "/recipes"));
    cJSON_AddNumberToObject(counts, "schemes", count_files(HMI_SD_MOUNT_POINT "/schemes"));
    cJSON_AddNumberToObject(counts, "calc", count_files(HMI_SD_MOUNT_POINT "/calc"));
    cJSON_AddNumberToObject(counts, "images", count_files(HMI_SD_MOUNT_POINT "/images"));
    cJSON_AddNumberToObject(counts, "lang", count_files(HMI_SD_MOUNT_POINT "/lang"));
    cJSON_AddNumberToObject(counts, "logs", count_files(HMI_SD_MOUNT_POINT "/logs"));
    cJSON_AddNumberToObject(counts, "verify", count_files(HMI_SD_MOUNT_POINT "/verify"));
    cJSON_AddNumberToObject(counts, "history", count_files(HMI_SD_MOUNT_POINT "/history"));
    cJSON_AddNumberToObject(counts, "backups", count_files(HMI_SD_MOUNT_POINT "/history/backups"));

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) return ESP_ERR_NO_MEM;

    bool ok = hmi_storage_write_file(HMI_SD_MOUNT_POINT "/manifest.json", json, strlen(json));
    free(json);
    if (!ok) return ESP_FAIL;
    ESP_LOGI(TAG, "manifest refreshed");
    return ESP_OK;
}

void hmi_data_store_set_controller_storage(bool ctrl_sd, bool hmi_owner, bool db_ready, bool verify_ready)
{
    s_ctrl_storage.controller_sd_ready = ctrl_sd;
    s_ctrl_storage.hmi_tf_owner = hmi_owner;
    s_ctrl_storage.controller_db_ready = db_ready;
    s_ctrl_storage.controller_verify_db_ready = verify_ready;
    s_ctrl_storage.valid = true;
}

hmi_controller_storage_t hmi_data_store_get_controller_storage(void)
{
    return s_ctrl_storage;
}

esp_err_t hmi_data_store_get_status_json(char *buf, size_t len)
{
    if (!buf || len == 0) return ESP_ERR_INVALID_ARG;
    bool ready = hmi_storage_sd_ready();
    hmi_controller_storage_t cs = s_ctrl_storage;
    int n = snprintf(buf, len,
                     "{\"storage_owner\":\"hmi_tf\",\"controller_sd_enabled\":false,\"hmi_sd_ready\":%s,\"manifest\":\"%s\","
                     "\"controller\":{\"valid\":%s,\"sd_ready\":%s,\"hmi_tf_owner\":%s,\"db_ready\":%s,\"verify_db_ready\":%s}}",
                     ready ? "true" : "false",
                     ready ? HMI_SD_MOUNT_POINT "/manifest.json" : "",
                     cs.valid ? "true" : "false",
                     cs.controller_sd_ready ? "true" : "false",
                     cs.hmi_tf_owner ? "true" : "false",
                     cs.controller_db_ready ? "true" : "false",
                     cs.controller_verify_db_ready ? "true" : "false");
    if (n < 0 || (size_t)n >= len) return ESP_ERR_INVALID_SIZE;
    return ESP_OK;
}

esp_err_t hmi_data_store_init(void)
{
    if (s_ready) return ESP_OK;
    if (!hmi_storage_sd_ready()) {
        ESP_LOGW(TAG, "HMI SD not ready; data store deferred");
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = hmi_storage_ensure_dirs();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ensure dirs failed: %s", esp_err_to_name(err));
        return err;
    }
    err = hmi_data_store_refresh_manifest();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "manifest refresh failed: %s", esp_err_to_name(err));
        /* not fatal - dirs exist */
    }
    s_ready = true;
    ESP_LOGI(TAG, "HMI data store ready (source of truth on HMI TF)");
    return ESP_OK;
}

bool hmi_data_store_ready(void)
{
    return s_ready && hmi_storage_sd_ready();
}
