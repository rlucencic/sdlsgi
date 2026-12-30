#include <string.h>
#include "emu/log.h"
#include "emu/nvs.h"
#include "settings.h"
#include "sgi.h"

#define NAMESPACE   "sgi"

static const char *TAG = "settings";

settings_t settings;

/* The IRIS Indigo R3000's memory: three banks of four SGI SIMMs, 2, 4 or
 * 8 MB each (8, 16 or 32 MB a bank): 16 to 96 MB (docs/hardware.md in
 * ../esp32sgi). IRIX 5.3 wants 32 MB or more; 4.0.5 runs in 16
 */
static const memory_t s_mem_ip12[] = {
    { 16, "16 MB" },
    { 32, "32 MB" },
    { 48, "48 MB" },
    { 64, "64 MB" },
    { 96, "96 MB" },
};

static const memory_t s_mem_ip22[] = {
    { 16, "16 MB" },
    { 32, "32 MB" },
    { 48, "48 MB" },
    { 64, "64 MB" },
    { 96, "96 MB" },
    { 128, "128 MB" },
};

const memory_t *settings_memories(int model, int *count)
{
    if (model == SGI_INDY) {
        *count = (int)(sizeof(s_mem_ip22) / sizeof(s_mem_ip22[0]));
        return s_mem_ip22;
    }
    *count = (int)(sizeof(s_mem_ip12) / sizeof(s_mem_ip12[0]));
    return s_mem_ip12;
}

void settings_defaults(int model)
{
    settings.model = (uint8_t)(model < SGI_MODELS ? model : SGI_INDIGO_R3000);
    settings.ram_mb = 32;
    settings.gfx = settings.model != SGI_INDIGO_R4000;
    settings.net = 1;
}

/* Settings that don't make a machine go back to its defaults */
static void validate(void)
{
    if (settings.model >= SGI_MODELS) {
        settings_defaults(SGI_INDIGO_R3000);
        return;
    }
    int n;
    const memory_t *m = settings_memories(settings.model, &n);
    bool ok = false;
    for (int i = 0; i < n; i++) {
        ok |= m[i].mb == settings.ram_mb;
    }
    if (!ok) {
        settings.ram_mb = m[n - 1].mb;
    }
    if (settings.gfx > 1) {
        settings.gfx = 1;
    }
    if (settings.net > 1) {
        settings.net = 1;
    }
}

void settings_load(void)
{
    settings_defaults(SGI_INDIGO_R3000);
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    nvs_get_u8(h, "model", &settings.model);
    nvs_get_u16(h, "ram_mb", &settings.ram_mb);
    nvs_get_u8(h, "gfx", &settings.gfx);
    nvs_get_u8(h, "net", &settings.net);
    nvs_close(h);
    settings_t before = settings;
    validate();
    if (memcmp(&before, &settings, sizeof(settings))) {
        EMU_LOGW(TAG, "settings didn't make a machine: back to its defaults");
    }
}

void settings_save(void)
{
    validate();
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        EMU_LOGW(TAG, "can't open the settings");
        return;
    }
    nvs_set_u8(h, "model", settings.model);
    nvs_set_u16(h, "ram_mb", settings.ram_mb);
    nvs_set_u8(h, "gfx", settings.gfx);
    nvs_set_u8(h, "net", settings.net);
    nvs_commit(h);
    nvs_close(h);
}
