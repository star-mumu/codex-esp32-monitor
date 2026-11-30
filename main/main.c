#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/usb_serial_jtag.h"
#include "cJSON.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "esp_lv_adapter.h"

static lv_obj_t *primary_label, *secondary_label, *status_label, *connection_label;
static lv_obj_t *elapsed_label, *approval_label;
static lv_obj_t *primary_bar, *secondary_bar;
static int64_t last_update;

static lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, uint32_t color, const lv_font_t *font)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_pos(obj, x, y);
    return obj;
}

static lv_obj_t *bar(lv_obj_t *screen, int y, uint32_t color)
{
    lv_obj_t *obj = lv_bar_create(screen);
    lv_obj_set_pos(obj, 36, y);
    lv_obj_set_size(obj, 408, 8);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x26354a), LV_PART_MAIN);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), LV_PART_INDICATOR);
    lv_bar_set_range(obj, 0, 100);
    return obj;
}

static void set_usage(cJSON *root, const char *key, lv_obj_t *text, lv_obj_t *progress)
{
    cJSON *entry = cJSON_GetObjectItemCaseSensitive(root, key);
    cJSON *used = cJSON_GetObjectItemCaseSensitive(entry, "used");
    cJSON *minutes = cJSON_GetObjectItemCaseSensitive(entry, "minutes");
    if (!cJSON_IsNumber(used) || !cJSON_IsNumber(minutes)) {
        lv_label_set_text(text, "Unavailable");
        lv_bar_set_value(progress, 0, LV_ANIM_OFF);
        return;
    }
    int percent = used->valueint;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    lv_label_set_text_fmt(text, "%d%% remaining", 100 - percent);
    lv_bar_set_value(progress, 100 - percent, LV_ANIM_OFF);
}

static void card(lv_obj_t *screen, int y, int height)
{
    lv_obj_t *obj = lv_obj_create(screen);
    lv_obj_set_pos(obj, 20, y);
    lv_obj_set_size(obj, 440, height);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x152233), 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(0x304057), 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_radius(obj, 12, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static void update(const char *line)
{
    cJSON *root = cJSON_Parse(line);
    if (!root || !cJSON_IsObject(root)) { cJSON_Delete(root); return; }
    if (esp_lv_adapter_lock(-1) != ESP_OK) { cJSON_Delete(root); return; }
    set_usage(root, "primary", primary_label, primary_bar);
    set_usage(root, "secondary", secondary_label, secondary_bar);
    cJSON *active = cJSON_GetObjectItemCaseSensitive(root, "active");
    cJSON *elapsed = cJSON_GetObjectItemCaseSensitive(root, "elapsed");
    if (cJSON_IsNumber(active) && active->valueint >= 0)
        lv_label_set_text_fmt(status_label, "%d active sessions", active->valueint);
    else lv_label_set_text(status_label, "Unavailable");
    if (cJSON_IsNumber(elapsed) && elapsed->valueint >= 0) {
        int seconds = elapsed->valueint;
        lv_label_set_text_fmt(elapsed_label, "Oldest: %02d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    } else lv_label_set_text(elapsed_label, "Elapsed: unavailable");
    cJSON *approval = cJSON_GetObjectItemCaseSensitive(root, "approval");
    lv_label_set_text(approval_label, cJSON_IsTrue(approval) ? "CHECK CODEX" : "Unknown");
    lv_obj_set_style_text_color(approval_label, lv_color_hex(cJSON_IsTrue(approval) ? 0xffd58b : 0xffffff), 0);
    lv_label_set_text(connection_label, "USB CONNECTED");
    last_update = esp_timer_get_time();
    esp_lv_adapter_unlock();
    cJSON_Delete(root);
}

void app_main(void)
{
    if (!bsp_display_start()) { ESP_LOGE("dashboard", "Display initialization failed"); return; }
    if (esp_lv_adapter_lock(-1) != ESP_OK) return;
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x0b1220), 0);
    label(screen, "Codex Status", 20, 20, 0xf4f7ff, &lv_font_montserrat_24);
    connection_label = label(screen, "WAITING FOR USB", 230, 25, 0x76d9bb, &lv_font_montserrat_16);
    card(screen, 64, 120);
    card(screen, 194, 50);
    card(screen, 254, 206);
    label(screen, "RUN STATUS", 36, 77, 0x9eafc5, &lv_font_montserrat_16);
    status_label = label(screen, "Unavailable", 36, 105, 0xffffff, &lv_font_montserrat_24);
    elapsed_label = label(screen, "Elapsed: unavailable", 36, 151, 0x9eafc5, &lv_font_montserrat_16);
    label(screen, "APPROVAL", 36, 210, 0x9eafc5, &lv_font_montserrat_16);
    approval_label = label(screen, "Unknown", 250, 210, 0xffffff, &lv_font_montserrat_16);
    label(screen, "PRIMARY LIMIT", 36, 270, 0x9eafc5, &lv_font_montserrat_16);
    primary_label = label(screen, "Unavailable", 36, 298, 0xffffff, &lv_font_montserrat_24);
    primary_bar = bar(screen, 334, 0x7daeff);
    label(screen, "SECONDARY LIMIT", 36, 358, 0x9eafc5, &lv_font_montserrat_16);
    secondary_label = label(screen, "Unavailable", 36, 386, 0xffffff, &lv_font_montserrat_24);
    secondary_bar = bar(screen, 422, 0x7daeff);
    esp_lv_adapter_unlock();

    usb_serial_jtag_driver_config_t config = { .tx_buffer_size = 1024, .rx_buffer_size = 2048 };
    if (usb_serial_jtag_driver_install(&config) != ESP_OK) { ESP_LOGE("dashboard", "USB driver failed"); return; }
    char line[512]; size_t length = 0;
    for (;;) {
        uint8_t data[128];
        int count = usb_serial_jtag_read_bytes(data, sizeof(data), pdMS_TO_TICKS(500));
        for (int i = 0; i < count; ++i) {
            if (data[i] == '\n') { line[length] = 0; update(line); length = 0; }
            else if (length < sizeof(line) - 1) line[length++] = (char)data[i];
            else length = 0;
        }
        if (last_update && esp_timer_get_time() - last_update > 30000000LL && esp_lv_adapter_lock(100) == ESP_OK) {
            lv_label_set_text(connection_label, "HOST DISCONNECTED");
            lv_label_set_text(status_label, "Unavailable");
            lv_label_set_text(elapsed_label, "Elapsed: unavailable");
            lv_label_set_text(approval_label, "Unknown");
            lv_obj_set_style_text_color(approval_label, lv_color_hex(0xffffff), 0);
            lv_label_set_text(primary_label, "Unavailable");
            lv_label_set_text(secondary_label, "Unavailable");
            lv_bar_set_value(primary_bar, 0, LV_ANIM_OFF);
            lv_bar_set_value(secondary_bar, 0, LV_ANIM_OFF);
            esp_lv_adapter_unlock();
        }
    }
}
