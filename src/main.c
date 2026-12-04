/*
 * Silicon Graphics IRIS Indigo R3000 (IP12) with SDL 3 (sdlsgi).
 *
 * The desktop's side (window, sound, keyboard, setup screen, web page,
 * console, settings, the data folder) is the shared runtime in ../sdlemu;
 * the machine is esp32sgi's components/sgi (platform independent; the
 * Tab5's project comes first). This file plugs it in: memory, settings,
 * the boot PROM from ~/sdlemu/sgi/roms, status.
 *
 * Phase 1 of TODO.md: the project, its settings and the boot PROM. The
 * MIPS CPU is phase 2: until then start() says so.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "emu/emu.h"
#include "emu/log.h"
#include "settings.h"
#include "sgi.h"

static const char *TAG = "main";

/* ---- Memory: the most an Indigo takes (96 MB), reserved once ---- */

static uint8_t *s_ram;

static void reserve_memory(void)
{
    settings_load();
    s_ram = calloc(1, 96u << 20);
    EMU_LOGI(TAG, "RAM 96 MB %s", s_ram ? "ok" : "MISSING");
}

static void storage(bool sd_card)
{
    (void)sd_card;
}

/* ---- The boot PROM: from the machine's roms/ folder, by name (ours,
 * MAME's) or else any file of the PROM's size with its text in it (either
 * byte order: sgi_prom_normalize()) ---- */

static uint8_t s_prom[512 * 1024];
static bool s_prom_ok;
static char s_prom_file[256];
static const sgi_prom_t *s_prom_known;

static const char *const s_prom_names[] = {
    "ip12prom.bin", "ip12prom.070-8088-xxx.u56", "ip12prom.070-8088-002.u56", "070-8088-001__a.u56", NULL,
};

static bool try_prom(sgi_model_t model, const char *name)
{
    const sgi_model_info_t *m = sgi_model_info(model);
    long n = emu_rom_read(name, s_prom, sizeof(s_prom));
    if (n != (long)m->prom_bytes) {
        return false;
    }
    const sgi_prom_t *known = sgi_prom_identify(s_prom, (size_t)n);  /* (the file as stored) */
    if (!sgi_prom_normalize(model, s_prom, (size_t)n)) {
        return false;
    }
    s_prom_known = known;
    snprintf(s_prom_file, sizeof(s_prom_file), "%s", name);
    return true;
}

static bool load_prom(sgi_model_t model)
{
    const sgi_model_info_t *m = sgi_model_info(model);
    s_prom_known = NULL;
    s_prom_file[0] = 0;
    for (int i = 0; s_prom_names[i]; i++) {
        if (try_prom(model, s_prom_names[i])) {
            return true;
        }
    }
    bool found = false;
    DIR *d = opendir(emu_rom_dir());
    struct dirent *e;
    while (d && !found && (e = readdir(d)) != NULL) {
        char path[1024];
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s", emu_rom_dir(), e->d_name);
        if (e->d_name[0] != '.' && stat(path, &st) == 0 && S_ISREG(st.st_mode) &&
            (uint64_t)st.st_size == m->prom_bytes) {
            found = try_prom(model, e->d_name);
        }
    }
    if (d) {
        closedir(d);
    }
    return found;
}

/* ---- The machine ---- */

static bool start(void)
{
    const sgi_model_info_t *m = sgi_model_info(settings.model);
    static char msg[640];
    if (!s_ram) {
        emu_set_message("Not enough memory for the workstation.");
        return false;
    }
    s_prom_ok = load_prom(settings.model);
    if (!s_prom_ok) {
        snprintf(msg, sizeof(msg), "No %s boot PROM (%u KB) in %s: see the README for where to find one.", m->name,
                 (unsigned)(m->prom_bytes >> 10), emu_rom_dir());
        emu_set_message(msg);
        return false;
    }
    EMU_LOGI(TAG, "boot PROM %s: %s", s_prom_file, s_prom_known ? s_prom_known->banner : "a dump not known");
    snprintf(msg, sizeof(msg), "%s, boot PROM %s, %s. The MIPS CPU isn't emulated yet: phase 2 of esp32sgi's "
             "TODO.md.", m->name, s_prom_known ? s_prom_known->banner : "(a dump not known)", s_prom_file);
    emu_set_message(msg);
    return false;
}

static void reset(void)
{
}

static void run_frame(void)
{
}

/* LG1 (Entry) graphics: 1024 x 768 (its refresh not known yet: 60 Hz) */
static void screen_mode(emu_screen_t *mode)
{
    mode->width = 1024;
    mode->height = 768;
    mode->hz = 60;
}

static uint32_t screen_signature(void)
{
    return 0;
}

static void render_line(int y, uint16_t *dst)
{
    (void)y;
    memset(dst, 0, 1024 * sizeof(uint16_t));
}

/* ---- The data folder: sgi/, its roms/ the boot PROM's (no drives yet:
 * SCSI is phase 5) ---- */

static const char *const extensions[] = { ".img", ".iso", NULL };

static const disks_config_t disks = {
    .folder = "sgi",
    .extensions = extensions,
    .description = "Disk images (.IMG, .ISO)",
    .title = "Disks",
    .button = "Disks",
    .nvs_namespace = "sgidisks",
    .drives = 0,
};

/* ---- Setup screen choices: Model (the Indigo R3000), Memory ---- */

enum { CHOICE_MODEL, CHOICE_MEMORY, CHOICES };

static const char *const model_names[] = { "Indigo R3000", "" };
static const char *const default_names[] = { "-", "" };

static int model_get(void)
{
    return settings.model;
}

static void model_set(int i)
{
    if (i >= 0 && i < SGI_MODELS && i != settings.model) {
        settings_defaults(i);
        settings_save();
    }
}

static int memory_get(void)
{
    int n;
    const memory_t *m = settings_memories(settings.model, &n);
    for (int i = 0; i < n; i++) {
        if (m[i].mb == settings.ram_mb) {
            return i;
        }
    }
    return n - 1;
}

static void memory_set(int i)
{
    int n;
    const memory_t *m = settings_memories(settings.model, &n);
    if (i >= 0 && i < n) {
        settings.ram_mb = m[i].mb;
        settings_save();
    }
}

static const char *s_memory_names[8];

static const char *const *choice_names(int i)
{
    if (i == CHOICE_MEMORY) {
        int n;
        const memory_t *m = settings_memories(settings.model, &n);
        for (int k = 0; k < n && k < 7; k++) {
            s_memory_names[k] = m[k].name;
        }
        s_memory_names[n < 7 ? n : 7] = "";
        return s_memory_names;
    }
    return NULL;
}

static const emu_choice_t choices[CHOICES] = {
    { "Model", model_names, model_get, model_set, false },
    { "Memory", default_names, memory_get, memory_set, false },
};

/* ---- Status ---- */

static void status(emu_json_t *j, int section)
{
    if (section != EMU_STATUS_ROWS) {
        return;
    }
    const sgi_model_info_t *m = sgi_model_info(settings.model);
    char text[512];
    snprintf(text, sizeof(text), "%s (%s): %s, %u MB <span class=\"dim\">(not running yet: the MIPS CPU is "
             "phase 2)</span>", m->name, m->board, m->cpu, (unsigned)settings.ram_mb);
    emu_json_row(j, "System", text);
    if (s_prom_ok) {
        snprintf(text, sizeof(text), "%s: %s", s_prom_file, s_prom_known ? s_prom_known->banner : "a dump not in the table");
    } else {
        snprintf(text, sizeof(text), "None found in the machine's roms/ folder");
    }
    emu_json_row(j, "Boot PROM", text);
}

static void console_info(char *buf, size_t len)
{
    snprintf(buf, len, "%s, %u MB, boot PROM %s", sgi_model_info(settings.model)->name, (unsigned)settings.ram_mb,
             !s_prom_ok ? "none" : s_prom_known ? "known" : "unknown");
}

static const emu_machine_t machine = {
    .name = "SGI IRIS Indigo",
    .short_name = "SGI",
    .view_width = 800,          /* 1024 x 768: 4:3 */
    .scale = EMU_SCALE_SMOOTH,
    .reserve_memory = reserve_memory,
    .storage = storage,
    .start = start,
    .reset = reset,
    .run_frame = run_frame,
    .screen_mode = screen_mode,
    .screen_signature = screen_signature,
    .render_line = render_line,
    .choices = choices,
    .choice_count = CHOICES,
    .choice_names = choice_names,
    .disks = &disks,
    .status = status,
    .console_info = console_info,
};

int main(int argc, char **argv)
{
    return emu_main(&machine, argc, argv);
}
