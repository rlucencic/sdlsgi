#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The machine, kept in the settings file (section "sgi") */
typedef struct {
    uint8_t model;          /* sgi_model_t: the IRIS Indigo R3000 */
    uint16_t ram_mb;        /* its memory */
    uint8_t gfx;            /* the graphics board: 0 none (a serial terminal), 1 LG1 */
    uint8_t net;            /* the Ethernet: 0 nothing on it, 1 esp32emu's usernet (a NAT) */
} settings_t;

extern settings_t settings;

/* The memory each model takes (the setup screen's Memory row) */
typedef struct {
    uint16_t mb;
    const char *name;       /* the button */
} memory_t;

const memory_t *settings_memories(int model, int *count);

/* The model's defaults */
void settings_defaults(int model);

void settings_load(void);
void settings_save(void);
