/*
 * Silicon Graphics IRIS Indigo R3000 (IP12) with SDL 3 (sdlsgi).
 *
 * The desktop's side (window, sound, keyboard, setup screen, web page,
 * console, settings, the data folder) is the shared runtime in ../sdlemu;
 * the machine is esp32sgi's components/sgi with its CPU components/mips
 * (platform independent; the Tab5's project comes first), the serial chip
 * and the terminal esp32emu's. This file plugs it in: memory, settings, the
 * boot PROM from ~/sdlemu/sgi/roms, the NVRAM in the data folder, serial
 * port 1 to the log and the console, the SCSI drives on images in
 * ~/sdlemu/sgi, status.
 *
 * Where it stands (esp32sgi's TODO.md): the PROM runs on serial port 1 (its
 * console without graphics, which isn't emulated yet); the window shows a
 * terminal on that port (what a real Indigo without a graphics board would
 * be talking to), the keyboard typing into it.
 */
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "emu/console.h"
#include "emu/emu.h"
#include "emu/log.h"
#include "ip12.h"
#include "settings.h"
#include "sgi.h"
#include "sgi_storage.h"
#include "term.h"

static const char *TAG = "main";

static uint64_t mono_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

/* ---- Memory: the most an Indigo takes (96 MB: three banks of 32), the
 * machine, its caches and the DSP's SRAM, reserved once ---- */

static uint8_t *s_ram;
static ip12_t *s_mach;
static void *s_cache;
static uint32_t *s_sram;
static bool s_running;
static uint32_t s_frame_rem;

static void reserve_memory(void)
{
    settings_load();
    s_ram = calloc(1, 96u << 20);
    s_mach = calloc(1, sizeof(*s_mach));
    s_cache = calloc(1, ip12_cache_bytes());
    s_sram = calloc(IP12_SRAM_WORDS, sizeof(uint32_t));
    EMU_LOGI(TAG, "RAM 96 MB %s", s_ram && s_mach && s_cache && s_sram ? "ok" : "MISSING");
}

/* The SCSI drives (sgi_storage.h): images read and written in place, no
 * bounce buffer needed on the desktop */
static void storage(bool sd_card)
{
    (void)sd_card;
    sgi_storage_init(NULL, 0);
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

/* ---- The NVRAM (the 93CS56's 128 words): <data>/sgi/ip12-nvram.bin, a new
 * one when there's none (the PROM's defaults, the console on serial port 1,
 * a random Ethernet address with SGI's 08:00:69) ---- */

static uint16_t s_nvram[IP12_NVRAM_WORDS];
static char s_nvram_path[1024];

static void nvram_load(void)
{
    snprintf(s_nvram_path, sizeof(s_nvram_path), "%s/sgi/ip12-nvram.bin", emu_data_dir());
    FILE *f = fopen(s_nvram_path, "rb");
    uint8_t b[2 * IP12_NVRAM_WORDS];
    if (f && fread(b, 1, sizeof(b), f) == sizeof(b)) {
        for (int i = 0; i < IP12_NVRAM_WORDS; i++) {
            s_nvram[i] = (uint16_t)(b[2 * i] << 8 | b[2 * i + 1]);
        }
        fclose(f);
        return;
    }
    if (f) {
        fclose(f);
    }
    uint8_t r[3] = { 0, 0, 0 };
    FILE *u = fopen("/dev/urandom", "rb");
    if (!u || fread(r, 1, 3, u) != 3) {
        uint32_t t = (uint32_t)time(NULL);
        r[0] = (uint8_t)(t >> 16);
        r[1] = (uint8_t)(t >> 8);
        r[2] = (uint8_t)t;
    }
    if (u) {
        fclose(u);
    }
    const uint8_t ether[6] = { 0x08, 0x00, 0x69, r[0], r[1], r[2] };
    ip12_nvram_new(s_nvram, ether);
    EMU_LOGI(TAG, "a new NVRAM: Ethernet 08:00:69:%02x:%02x:%02x", r[0], r[1], r[2]);
}

static void nvram_save(void)
{
    if (!s_running || !ip12_nvram_changed(s_mach) || !s_nvram_path[0]) {
        return;
    }
    uint8_t b[2 * IP12_NVRAM_WORDS];
    for (int i = 0; i < IP12_NVRAM_WORDS; i++) {
        b[2 * i] = (uint8_t)(s_nvram[i] >> 8);
        b[2 * i + 1] = (uint8_t)s_nvram[i];
    }
    FILE *f = fopen(s_nvram_path, "wb");
    if (!f || fwrite(b, 1, sizeof(b), f) != sizeof(b)) {
        EMU_LOGW(TAG, "can't write %s", s_nvram_path);
    }
    if (f) {
        fclose(f);
    }
}

static int64_t host_time(void *ctx)
{
    (void)ctx;
    return (int64_t)time(NULL);
}

/* ---- Serial port 1: its output a line at a time to the log and kept for
 * the console's Y; the console's T and the keyboard typed into it ---- */

static char s_tty_line[256];
static int s_tty_len;
static char s_tty_ring[8192];
static unsigned s_tty_pos;
static pthread_mutex_t s_type_mutex = PTHREAD_MUTEX_INITIALIZER;
static char s_type_buf[4096];
static unsigned s_type_head, s_type_tail;

/* The terminal on serial port 1, drawn in the window: grey on black */
static term_t s_term;

static void serial_tx(void *ctx, int line, uint8_t byte)
{
    (void)ctx;
    if (line != IP12_PORT1) {
        return;
    }
    term_put(&s_term, byte);
    s_tty_ring[s_tty_pos++ % sizeof(s_tty_ring)] = (char)byte;
    if (byte == '\n' || s_tty_len == (int)sizeof(s_tty_line) - 1) {
        s_tty_line[s_tty_len] = 0;
        EMU_LOGI("port1", "%s", s_tty_line);
        s_tty_len = 0;
    } else if (byte >= 0x20 && byte < 0x7F) {
        s_tty_line[s_tty_len++] = (char)byte;
    }
}

static void type_bytes(const uint8_t *bytes, int n)
{
    pthread_mutex_lock(&s_type_mutex);
    for (int i = 0; i < n && s_type_head - s_type_tail < sizeof(s_type_buf); i++) {
        s_type_buf[s_type_head++ % sizeof(s_type_buf)] = (char)bytes[i];
    }
    pthread_mutex_unlock(&s_type_mutex);
}

static void type_text(const char *text)
{
    for (; *text; text++) {
        uint8_t c = *text == '\n' ? '\r' : (uint8_t)*text;
        type_bytes(&c, 1);
    }
}

static void type_drain(void)
{
    pthread_mutex_lock(&s_type_mutex);
    while (s_type_tail != s_type_head &&
           ip12_serial_input(s_mach, IP12_PORT1, (uint8_t)s_type_buf[s_type_tail % sizeof(s_type_buf)])) {
        s_type_tail++;
    }
    pthread_mutex_unlock(&s_type_mutex);
}

static bool typing(void)
{
    pthread_mutex_lock(&s_type_mutex);
    bool busy = s_type_head != s_type_tail;
    pthread_mutex_unlock(&s_type_mutex);
    if (!busy && s_running) {
        const z8530_channel_t *c = &s_mach->scc[1].z.ch[Z8530_B];
        busy = c->rx_head != c->rx_tail || c->rx_n > 0;
    }
    return busy;
}

/* The keyboard: keys as the terminal on serial port 1 sends them (a US
 * layout); the Indigo's own keyboard isn't emulated yet
 */
static uint8_t s_mods;

static void hid_key(uint8_t usage, bool pressed)
{
    if (usage >= 0xE0 && usage <= 0xE7) {
        s_mods = (uint8_t)(pressed ? s_mods | (1u << (usage - 0xE0)) : s_mods & ~(1u << (usage - 0xE0)));
        return;
    }
    uint8_t out[4];
    int n = pressed ? term_key(usage, (s_mods & 0x22) != 0, (s_mods & 0x11) != 0, out) : 0;
    if (n) {
        type_bytes(out, n);
    }
}

/*   T <text>   typed into serial port 1 (\n Return)
 *   Y          what serial port 1 printed last (up to 8 KB)
 */
static bool console_command(const char *line)
{
    if (line[0] == 'T') {
        static char text[256];
        const char *p = line + 1;
        while (*p == ' ') {
            p++;
        }
        int n = 0;
        for (; *p && n < (int)sizeof(text) - 1; p++) {
            if (p[0] == '\\' && p[1] == 'n') {
                text[n++] = '\n';
                p++;
            } else {
                text[n++] = *p;
            }
        }
        text[n] = 0;
        type_text(text);
        return true;
    }
    if (!strcmp(line, "Y")) {
        unsigned n = s_tty_pos < sizeof(s_tty_ring) ? s_tty_pos : (unsigned)sizeof(s_tty_ring);
        for (unsigned i = s_tty_pos - n; i != s_tty_pos; i++) {
            emu_console_printf("%c", s_tty_ring[i % sizeof(s_tty_ring)]);
        }
        emu_console_printf("\n");
        return true;
    }
    return false;
}

/* ---- The machine ---- */

static void machine_log(void *ctx, const char *text)
{
    (void)ctx;
    EMU_LOGI("ip12", "%s", text);
}

static bool start(void)
{
    const sgi_model_info_t *m = sgi_model_info(settings.model);
    static char msg[640];
    if (!s_ram || !s_mach || !s_cache || !s_sram) {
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
    ip12_config_t cfg = { .prom = s_prom, .cache_mem = s_cache, .sram = s_sram, .nvram = s_nvram,
                          .log = machine_log, .serial_tx = serial_tx, .time_now = host_time };
    sgi_storage_bus(cfg.scsi);
    if (!ip12_memory_banks(settings.ram_mb, cfg.bank_mb)) {
        emu_set_message("No Indigo has that much memory.");
        return false;
    }
    memset(s_ram, 0, 96u << 20);
    size_t off = 0;
    for (int i = 0; i < IP12_BANKS; i++) {
        if (cfg.bank_mb[i]) {
            cfg.bank_ram[i] = s_ram + off;
            off += (size_t)cfg.bank_mb[i] << 20;
        }
    }
    nvram_load();
    term_init(&s_term, 1024, 768, 0xC618, 0x0000);
    ip12_init(s_mach, &cfg);
    s_frame_rem = 0;
    s_running = true;
    EMU_LOGI(TAG, "%s, %u MB (banks %u, %u, %u MB), boot PROM %s: %s", m->name, (unsigned)settings.ram_mb,
             cfg.bank_mb[0], cfg.bank_mb[1], cfg.bank_mb[2], s_prom_file,
             s_prom_known ? s_prom_known->banner : "a dump not known");
    return true;
}

static void reset(void)
{
    if (s_running) {
        ip12_reset(s_mach, IP12_RESET_SYSRESET);
    }
}

/* A frame of the 60 Hz screen: the CPU's clocks in it */
static void run_frame(void)
{
    if (!s_running) {
        return;
    }
    uint32_t hz = s_mach->info->cpu_hz;
    uint64_t clocks = (hz + s_frame_rem) / 60;
    s_frame_rem = (hz + s_frame_rem) % 60;
    type_drain();
    sgi_storage_poll((uint64_t)mono_us());
    ip12_run(s_mach, s_mach->cpu.clk + clocks);
}

/* LG1's screen, 1024 x 768 at 60 Hz: the terminal on serial port 1 (no
 * graphics yet)
 */
static void screen_mode(emu_screen_t *mode)
{
    mode->width = 1024;
    mode->height = 768;
    mode->hz = 60;
}

static uint32_t screen_signature(void)
{
    return term_signature(&s_term);
}

static void render_line(int y, uint16_t *dst)
{
    term_render_line(&s_term, y, dst);
}

/* ---- The data folder: sgi/ (its roms/ the boot PROM's): images for the
 * four drives (Disk 1 at SCSI ID 1, Disk 2 at 2, the CD-ROM at 4, the
 * floppy at 3); blank disks the size of SGI's, blank floppies ---- */

static const char *const extensions[] = { ".img", ".iso", ".raw", ".hd", ".flp", NULL };
static const char *const drive_names[] = { "Disk 1", "Disk 2", "CD-ROM", "Floppy" };
static disks_size_t s_sizes[8];

static bool drive_insert(int drive, const char *path)
{
    return sgi_storage_insert(drive, path);
}

static bool drive_accepts(int drive, const char *name)
{
    if (sgi_storage_kind(drive) != SGI_DRIVE_FLOPPY) {
        return true;
    }
    char path[1300];
    struct stat st;
    disks_path(path, sizeof(path), name);
    return stat(path, &st) == 0 && (st.st_size == 737280 || st.st_size == 1474560);
}

static bool drive_takes_blank(int drive)
{
    return sgi_storage_kind(drive) != SGI_DRIVE_CDROM;
}

static uint32_t drive_default_size(int drive)
{
    return sgi_storage_kind(drive) == SGI_DRIVE_FLOPPY ? 1474560u : (uint32_t)sgi_blank_sizes[0].bytes;
}

static bool drive_create(const char *path, uint32_t bytes)
{
    return sgi_storage_create(path, bytes);
}

static disks_config_t disks = {
    .folder = "sgi",
    .extensions = extensions,
    .description = "Disk, CD-ROM and floppy images (.IMG, .ISO, .RAW, .HD, .FLP)",
    .title = "SCSI drives",
    .button = "Drives",
    .nvs_namespace = "sgidisks",
    .drives = SGI_STORAGE_DRIVES,
    .drive_names = drive_names,
    .new_prefix = "BLANK",
    .new_extension = ".img",
    .sizes = s_sizes,
    .max_upload = 4ull * 1024 * 1024 * 1024,
    .insert = drive_insert,
    .eject = sgi_storage_eject,
    .path = sgi_storage_path,
    .write_protected = sgi_storage_write_protected,
    .create = drive_create,
    .accepts = drive_accepts,
    .takes_blank = drive_takes_blank,
    .default_size = drive_default_size,
};

static void disks_sizes(void)
{
    for (int i = 0; i < sgi_blank_size_count && i < 8; i++) {
        s_sizes[i].bytes = (uint32_t)sgi_blank_sizes[i].bytes;
        s_sizes[i].label = sgi_blank_sizes[i].label;
    }
    disks.size_count = sgi_blank_size_count < 8 ? sgi_blank_size_count : 8;
}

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

static uint64_t s_insns_before;
static uint32_t s_mips_x100;

static void every_second(void)
{
    if (s_running) {
        uint64_t n = s_mach->cpu.insns;
        s_mips_x100 = (uint32_t)((n - s_insns_before) / 10000);
        s_insns_before = n;
    }
    nvram_save();
}

/* The drives for the web page: the image, the counters, the free space as
 * its filesystems count it (sgi_storage_space())
 */
static void drives_status(emu_json_t *j)
{
    for (int d = 0; d < SGI_STORAGE_DRIVES; d++) {
        const scsi_target_t *t = sgi_storage_target(d);
        char detail[96];
        snprintf(detail, sizeof(detail), "SCSI ID %d: %s %s", sgi_storage_id(d),
                 t->drive.vendor ? t->drive.vendor : "", t->drive.product ? t->drive.product : "");
        uint64_t free_bytes, size = sgi_storage_space(d, &free_bytes);
        bool light = s_running && s_mach->scsi.connected && s_mach->scsi.t == t;
        const char *name = disks_name(d);
        emu_json_drive_space(j, sgi_storage_drive_name(d), name, sgi_storage_write_protected(d), light, t->reads,
                             t->writes, scsi_present(t) ? detail : NULL, free_bytes, size);
    }
}

static void status(emu_json_t *j, int section)
{
    if (section == EMU_STATUS_DRIVES) {
        drives_status(j);
        return;
    }
    const sgi_model_info_t *m = sgi_model_info(settings.model);
    char text[512];
    snprintf(text, sizeof(text), "%s (%s): %s, %u MB <span class=\"dim\">(no graphics, network or keyboard yet: "
             "esp32sgi's TODO.md)</span>", m->name, m->board, m->cpu, (unsigned)settings.ram_mb);
    emu_json_row(j, "System", text);
    uint32_t free_kb, total_kb, user_kb;
    if (s_running && sgi_storage_irix_memory(s_mach, &free_kb, &total_kb, &user_kb)) {
        snprintf(text, sizeof(text), "IRIX: %u KB of %u KB free <span class=\"dim\">(its kernel's freemem; "
                 "%u KB for programs, the rest the kernel's)</span>", (unsigned)free_kb, (unsigned)total_kb,
                 (unsigned)user_kb);
        emu_json_row_bar(j, "Free RAM", text, 100 - (int)((uint64_t)free_kb * 100 / total_kb));
    }
    if (s_prom_ok) {
        snprintf(text, sizeof(text), "%s: %s", s_prom_file, s_prom_known ? s_prom_known->banner : "a dump not in the table");
    } else {
        snprintf(text, sizeof(text), "None found in the machine's roms/ folder");
    }
    emu_json_row(j, "Boot PROM", text);
    if (s_running) {
        const mips_t *c = &s_mach->cpu;
        snprintf(text, sizeof(text), "PC %08X, Status %08X; %u.%02u million instructions a second, %llu resets, "
                 "console LED %s", (unsigned)c->pc, (unsigned)c->status, (unsigned)(s_mips_x100 / 100),
                 (unsigned)(s_mips_x100 % 100), (unsigned long long)s_mach->resets, ip12_led(s_mach) ? "on" : "off");
        emu_json_row(j, "CPU", text);
    }
}

static void console_info(char *buf, size_t len)
{
    snprintf(buf, len, "PC %08X insns %llu MIPS %u.%02u resets %llu", s_running ? (unsigned)s_mach->cpu.pc : 0,
             s_running ? (unsigned long long)s_mach->cpu.insns : 0ull, (unsigned)(s_mips_x100 / 100),
             (unsigned)(s_mips_x100 % 100), s_running ? (unsigned long long)s_mach->resets : 0ull);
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
    .hid_key = hid_key,
    .choices = choices,
    .choice_count = CHOICES,
    .choice_names = choice_names,
    .disks = &disks,
    .status = status,
    .console_info = console_info,
    .console_command = console_command,
    .typing = typing,
    .every_second = every_second,
};

int main(int argc, char **argv)
{
    disks_sizes();
    return emu_main(&machine, argc, argv);
}
