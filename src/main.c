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
 * Where it stands (esp32sgi's TODO.md): with LG1 graphics (the setup's
 * Graphics row) the window shows its 1024 x 768 screen, the keyboard and
 * mouse are the Indigo's own (SGI's keyboard codes, its five-byte mouse
 * blocks) and the PROM's console is graphics; without, the window is a
 * terminal on serial port 1 (what an Indigo without graphics talks to) and
 * the keyboard types into it. The console's V shows the other one: the
 * keys go to what's shown.
 */
#include <dirent.h>
#include "emu/thread.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "emu/console.h"
#include "emu/emu.h"
#include "emu/log.h"
#include "ip12.h"
#include "ip22.h"
#include "newport.h"
#include "settings.h"
#include "sgi.h"
#include "sgi_storage.h"
#include "term.h"
#include "usernet.h"
#include "emudbg.h"
#include "mips_dbg.h"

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
static ip22_t *s_indy;
static void *s_indy_cache;
static newport_t *s_newport;
static uint32_t *s_newport_fb;
static bool s_is_indy;
static lg1_t *s_gfx;                    /* LG1 and its memory (1 MB of video RAM, the VC1's 32 KB) */
static uint8_t *s_gfx_mem;
static uint8_t *s_gfx_frames;           /* the copies of its picture the presenter shows (lg1_frames()) */
static bool s_show_gfx;                 /* the window shows LG1/Newport's screen (else the terminal); keys follow */
static void *s_cache;
static uint32_t *s_sram;
static dsp56k_t *s_dsp;                 /* the DSP56001 and its sound on the way out */
static int16_t *s_dsp_audio;
static uint32_t *s_dsp_ops;                     /* its decoded instructions */
static bool s_running;
static uint32_t s_frame_rem;

static void reserve_memory(void)
{
    settings_load();
    s_ram = calloc(1, 128u << 20);
    s_mach = calloc(1, sizeof(*s_mach));
    s_indy = calloc(1, sizeof(*s_indy));
    s_cache = calloc(1, ip12_cache_bytes());
    s_indy_cache = calloc(1, ip22_cache_bytes());
    s_sram = calloc(IP12_SRAM_WORDS, sizeof(uint32_t));
    s_dsp = calloc(1, sizeof(*s_dsp));
    s_dsp_audio = calloc(IP12_AUDIO_FRAMES * 2, sizeof(int16_t));
    s_dsp_ops = malloc(DSP56K_OPS_FULL * sizeof(uint32_t));
    s_gfx = calloc(1, sizeof(*s_gfx));
    s_gfx_mem = malloc(LG1_MEM_BYTES);
    s_gfx_frames = malloc(LG1_FRAME_BYTES);
    s_newport = calloc(1, sizeof(*s_newport));
    s_newport_fb = calloc(1, NEWPORT_FB_BYTES);
    EMU_LOGI(TAG, "RAM 128 MB %s", s_ram && s_mach && s_indy && s_cache && s_indy_cache && s_sram &&
             s_gfx && s_gfx_mem && s_gfx_frames && s_newport && s_newport_fb ? "ok" : "MISSING");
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
    "ip24prom.bin", "ip22prom.bin", "ip24prom.070-9101-011.bin", "ip22prom.070-1367-012.bin",
    "ip20prom.bin", "ip12prom.bin", "ip12prom.070-8088-xxx.u56", "ip12prom.070-8088-002.u56", "070-8088-001__a.u56", NULL,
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
    const char *tag = settings.model == SGI_INDY ? "ip24" :
                      settings.model == SGI_INDIGO_R4000 ? "ip20" : "ip12";
    snprintf(s_nvram_path, sizeof(s_nvram_path), "%s/sgi/%s-nvram.bin", emu_data_dir(), tag);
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
    bool dirty = s_is_indy ? ip22_nvram_changed(s_indy) : ip12_nvram_changed(s_mach);
    if (!s_running || !dirty || !s_nvram_path[0]) {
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

/* The console in the NVRAM follows the Graphics choice, as `setenv console`
 * would: LG1 makes a serial console ('d', 's') graphics ('g'), no graphics
 * makes a graphics console serial; an NVRAM whose checksum is wrong is left
 * to the PROM (it writes its own defaults)
 */
static void nvram_console(bool gfx)
{
    uint8_t c = (uint8_t)(s_nvram[14] >> 8), want = c;
    if ((uint8_t)s_nvram[24] != ip12_nvram_checksum(s_nvram)) {
        return;
    }
    if (gfx && (c == 'd' || c == 's')) {
        want = 'g';
    } else if (!gfx && (c == 'g' || c == 'G')) {
        want = 'd';
    }
    if (want != c) {
        s_nvram[14] = (uint16_t)(want << 8 | (s_nvram[14] & 0xFF));
        s_nvram[24] = (uint16_t)((s_nvram[24] & 0xFF00) | ip12_nvram_checksum(s_nvram));
        EMU_LOGI(TAG, "the NVRAM's console: %c (the Graphics choice)", want);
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
static emu_mutex_t s_type_mutex = EMU_MUTEX_INIT;
static char s_type_buf[4096];
static unsigned s_type_head, s_type_tail;
/* The Indigo's keyboard's strokes waiting (with LG1 shown, below) */
static emu_mutex_t s_in_mutex = EMU_MUTEX_INIT;
static int16_t s_keys[512];             /* key codes, 0x100 set: released */
static unsigned s_keys_head, s_keys_tail;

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
    emu_mutex_lock(&s_type_mutex);
    for (int i = 0; i < n && s_type_head - s_type_tail < sizeof(s_type_buf); i++) {
        s_type_buf[s_type_head++ % sizeof(s_type_buf)] = (char)bytes[i];
    }
    emu_mutex_unlock(&s_type_mutex);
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
    emu_mutex_lock(&s_type_mutex);
    while (s_type_tail != s_type_head) {
        uint8_t ch = (uint8_t)s_type_buf[s_type_tail % sizeof(s_type_buf)];
        bool ok = s_is_indy ? ip22_serial_input(s_indy, IP22_PORT1, ch)
                            : ip12_serial_input(s_mach, IP12_PORT1, ch);
        if (!ok) break;
        s_type_tail++;
    }
    emu_mutex_unlock(&s_type_mutex);
}

static bool typing(void)
{
    emu_mutex_lock(&s_type_mutex);
    bool busy = s_type_head != s_type_tail;
    emu_mutex_unlock(&s_type_mutex);
    emu_mutex_lock(&s_in_mutex);
    busy = busy || s_keys_head != s_keys_tail;
    emu_mutex_unlock(&s_in_mutex);
    if (!busy && s_running) {
        const z8530_channel_t *c = s_is_indy ? &s_indy->scc.z.ch[Z8530_B]
                                             : &s_mach->scc[1].z.ch[Z8530_B];
        busy = c->rx_head != c->rx_tail || c->rx_n > 0;
    }
    return busy;
}

/* ---- The Indigo's keyboard and mouse (with LG1 shown): events from the
 * runtime's tasks queued here, given to the machine between frames; text
 * for the console's T as key strokes, one a frame (the keyboard's line
 * carries one byte in 16.7 ms at 600 baud) ---- */

static int s_mouse_dx, s_mouse_dy;
static uint8_t s_mouse_buttons;
static bool s_mouse_moved;

static void key_push(int code, bool down)
{
    emu_mutex_lock(&s_in_mutex);
    if (s_keys_head - s_keys_tail < sizeof(s_keys) / sizeof(s_keys[0])) {
        s_keys[s_keys_head++ % (sizeof(s_keys) / sizeof(s_keys[0]))] = (int16_t)(code | (down ? 0 : 0x100));
    }
    emu_mutex_unlock(&s_in_mutex);
}

/* ASCII -> USB HID usage (US layout) for Indy PS/2 keyboard T command */
static int hid_from_ascii(unsigned char c, bool *shift)
{
    *shift = false;
    if (c >= 'a' && c <= 'z') return 0x04 + (c - 'a');
    if (c >= 'A' && c <= 'Z') { *shift = true; return 0x04 + (c - 'A'); }
    if (c >= '1' && c <= '9') return 0x1E + (c - '1');
    if (c == '0') return 0x27;
    switch (c) {
    case '\r': case '\n': return 0x28;
    case 0x1B: return 0x29;
    case '\b': return 0x2A;
    case '\t': return 0x2B;
    case ' ':  return 0x2C;
    case '-':  return 0x2D;
    case '=':  return 0x2E;
    case '[':  return 0x2F;
    case ']':  return 0x30;
    case '\\': return 0x31;
    case ';':  return 0x33;
    case '\'': return 0x34;
    case '`':  return 0x35;
    case ',':  return 0x36;
    case '.':  return 0x37;
    case '/':  return 0x38;
    case '!':  *shift = true; return 0x1E;
    case '@':  *shift = true; return 0x1F;
    case '#':  *shift = true; return 0x20;
    case '$':  *shift = true; return 0x21;
    case '%':  *shift = true; return 0x22;
    case '^':  *shift = true; return 0x23;
    case '&':  *shift = true; return 0x24;
    case '*':  *shift = true; return 0x25;
    case '(':  *shift = true; return 0x26;
    case ')':  *shift = true; return 0x27;
    case '_':  *shift = true; return 0x2D;
    case '+':  *shift = true; return 0x2E;
    case '{':  *shift = true; return 0x2F;
    case '}':  *shift = true; return 0x30;
    case '|':  *shift = true; return 0x31;
    case ':':  *shift = true; return 0x33;
    case '"':  *shift = true; return 0x34;
    case '~':  *shift = true; return 0x35;
    case '<':  *shift = true; return 0x36;
    case '>':  *shift = true; return 0x37;
    case '?':  *shift = true; return 0x38;
    default:   return -1;
    }
}

/* Typed text as the keys a US keyboard types it with */
static void key_text(const char *text)
{
    for (; *text; text++) {
        bool shift;
        int code = s_is_indy
            ? hid_from_ascii((unsigned char)*text, &shift)
            : sgikbd_from_ascii(*text == '\n' ? '\r' : (unsigned char)*text, &shift);
        if (code < 0) {
            continue;
        }
        int sh_code = s_is_indy ? 0xE1 : 5;
        if (shift) {
            key_push(sh_code, true);
        }
        key_push(code, true);
        key_push(code, false);
        if (shift) {
            key_push(sh_code, false);
        }
    }
}

static void input_drain(void)
{
    emu_mutex_lock(&s_in_mutex);
    if (s_keys_tail != s_keys_head) {                   /* one key stroke a frame */
        int k = s_keys[s_keys_tail++ % (sizeof(s_keys) / sizeof(s_keys[0]))];
        if (s_is_indy) {
            ip22_ps2_key(s_indy, (uint8_t)(k & 0xFF), !(k & 0x100));
        } else {
            ip12_key(s_mach, k & 0xFF, !(k & 0x100));
        }
    }
    if (s_mouse_moved) {
        if (s_is_indy) {
            ip22_ps2_mouse(s_indy, s_mouse_dx, s_mouse_dy, s_mouse_buttons);
        } else {
            ip12_mouse(s_mach, s_mouse_dx, s_mouse_dy, s_mouse_buttons);
        }
        s_mouse_dx = s_mouse_dy = 0;
        s_mouse_moved = false;
    }
    emu_mutex_unlock(&s_in_mutex);
}

/* The keys held on the Indigo's keyboard let go (the view changed) */
static void keys_release(void)
{
    if (!s_running || s_is_indy) {
        return;
    }
    for (int c = 0; c < SGIKBD_KEYS; c++) {
        if (sgikbd_held(&s_mach->kbd, c)) {
            key_push(c, false);
        }
    }
}

/* The keyboard: with LG1/Newport shown, the machine's own keyboard;
 * else keys as the terminal on serial port 1 sends them (a US layout)
 */
static uint8_t s_mods;

static void hid_key(uint8_t usage, bool pressed)
{
#ifdef __APPLE__
    if (usage == 0x64) {
        usage = 0x35;
    }
#endif
    if (s_show_gfx) {
        if (s_is_indy) {
            key_push(usage, pressed);
        } else {
            int code = sgikbd_from_hid(usage);
            if (code >= 0) {
                key_push(code, pressed);
            }
        }
        return;
    }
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

/* The mouse: the Indigo's (on SCC 0's channel B), a host pixel a count */
static void hid_mouse(int dx, int dy, uint8_t buttons)
{
    emu_mutex_lock(&s_in_mutex);
    s_mouse_dx += dx;
    s_mouse_dy += dy;
    s_mouse_buttons = buttons;
    s_mouse_moved = true;
    emu_mutex_unlock(&s_in_mutex);
}

/* The view: LG1's screen or the terminal (no LG1: the terminal) */
static void show(bool gfx)
{
    gfx = gfx && settings.gfx && s_running;
    if (gfx != s_show_gfx) {
        keys_release();
        s_mods = 0;
        s_show_gfx = gfx;
    }
}

/*   T <text>   typed into what's shown (\n Return): serial port 1, or the
 *              Indigo's keyboard with LG1's screen shown
 *   Y          what serial port 1 printed last (up to 8 KB)
 *   V [g|t]    show LG1's screen or the terminal (no argument: the other)
 *   K <code> 0|1   a key on the Indigo's keyboard (its code) up or down
 *   M <dx> <dy> <buttons>   the mouse (1 left, 2 right, 4 middle)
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
        if (s_show_gfx) {
            key_text(text);
        } else {
            type_text(text);
        }
        return true;
    }
    if (line[0] == 'V' && (line[1] == 0 || line[1] == ' ')) {
        const char *a = line + 1;
        while (*a == ' ') {
            a++;
        }
        show(*a ? *a == 'g' : !s_show_gfx);
        emu_console_printf("showing %s\n", s_show_gfx ? (s_is_indy ? "Newport's screen" : "LG1's screen") : "the terminal on serial port 1");
        return true;
    }
    if (line[0] == 'K' && line[1] == ' ') {
        int code, down;
        if (sscanf(line + 2, "%i %d", &code, &down) == 2) {
            key_push(code & 0x7F, down != 0);
            return true;
        }
    }
    if (line[0] == 'M' && line[1] == ' ') {
        int dx, dy, b;
        if (sscanf(line + 2, "%d %d %d", &dx, &dy, &b) == 3) {
            hid_mouse(dx, dy, (uint8_t)b);
            return true;
        }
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

/* ---- The Ethernet on esp32emu's usernet (the Network row): 192.0.2.0/24,
 * IRIX's own 192.0.2.1 on it, the gateway 192.0.2.2 this computer (its
 * 127.0.0.1) and the way out, DNS at 192.0.2.3; this computer's ports
 * forwarded to IRIX's (127.0.0.1 only), by default 2323 to telnet, or as
 * SDLSGI_FORWARDS lists them: <port>:<IRIX's port>[,...] ---- */

static usernet_t *s_net;
static uint8_t s_net_buf[IP12_ENET_MAX];
static usernet_config_t s_net_cfg;

static void net_send(void *ctx, const uint8_t *frame, int len)
{
    (void)ctx;
    if (s_net) {
        usernet_from_guest(s_net, frame, len);
    }
}

static void net_log(void *ctx, const char *text)
{
    (void)ctx;
    EMU_LOGW(TAG, "%s", text);
}

static void net_stop(void)
{
    usernet_free(s_net);
    s_net = NULL;
}

/* A new network for a new machine (its connections are the old one's) */
static void net_start(void)
{
    net_stop();
    usernet_config_t nc = { .loopback_only = true, .log = net_log };
    const char *spec = getenv("SDLSGI_FORWARDS");
    for (const char *p = spec ? spec : "2323:23"; p && *p && nc.nfwd < USERNET_FORWARDS;) {
        unsigned h, g;
        if (sscanf(p, "%u:%u", &h, &g) == 2 && h && h < 65536 && g && g < 65536) {
            nc.fwd[nc.nfwd].host_port = (uint16_t)h;
            nc.fwd[nc.nfwd++].guest_port = (uint16_t)g;
        } else {
            EMU_LOGW(TAG, "SDLSGI_FORWARDS: %s: not <port>:<IRIX's port>[,...]", p);
            break;
        }
        p = strchr(p, ',');
        p = p ? p + 1 : NULL;
    }
    s_net_cfg = nc;
    s_net = usernet_new(&nc);
    if (!s_net) {
        EMU_LOGW(TAG, "no network: usernet couldn't start");
    }
}

/* Each frame: the sockets, then the frames the Indigo has buffers for */
static void net_poll(void)
{
    if (!s_net) {
        return;
    }
    usernet_poll(s_net, (uint32_t)(mono_us() / 1000));
    const uint8_t *f;
    int n;
    while ((n = usernet_peek(s_net, &f)) > 0) {
        int rc = s_is_indy ? ip22_net_receive(s_indy, f, n)
                           : ip12_net_receive(s_mach, f, n);
        if (rc == IP12_NET_BUSY) break;
        usernet_pop(s_net);
    }
}

static void render_line(int y, uint16_t *dst);

#if EMUDBG_ENABLED
static uint8_t dbg_peek(void *ctx, uint32_t addr)
{
    int b = s_is_indy ? ip22_peek(ctx, addr) : ip12_peek(ctx, addr);
    return b >= 0 ? (uint8_t)b : 0xFF;
}

static void dbg_poke(void *ctx, uint32_t addr, uint8_t v)
{
    if (s_is_indy) ip22_poke(ctx, addr, v);
    else ip12_poke(ctx, addr, v);
}

static void dbg_where(char *buf, size_t len)
{
    uint64_t clk = s_is_indy ? s_indy->cpu.clk : s_mach->cpu.clk;
    snprintf(buf, len, "clk %llu", (unsigned long long)clk);
}

static void dbg_reset(void)
{
    if (s_running) {
        if (s_is_indy) ip22_reset(s_indy);
        else ip12_reset(s_mach, IP12_RESET_POWER);
    }
}

static void dbg_screen(int *w, int *h)
{
    *w = (s_is_indy && s_show_gfx) ? NEWPORT_WIDTH : 1024;
    *h = (s_is_indy && s_show_gfx) ? NEWPORT_HEIGHT : 768;
}

static emudbg_cpu_t s_dbg_cpu;
static const emudbg_machine_t s_dbg_machine = {
    .name = "SGI IRIS Indigo",
    .cpus = &s_dbg_cpu,
    .cpu_count = 1,
    .where = dbg_where,
    .reset = dbg_reset,
    .screen = dbg_screen,
    .render_line = render_line,
    .type = type_text,
};
#endif

static bool start(void)
{
    const sgi_model_info_t *m = sgi_model_info(settings.model);
    static char msg[640];
    if (!s_ram || !s_mach || !s_indy || !s_cache || !s_indy_cache || !s_sram || !s_dsp ||
        !s_dsp_audio || !s_gfx || !s_gfx_mem || !s_newport || !s_newport_fb) {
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
    s_is_indy = (settings.model == SGI_INDY);
    if (s_is_indy) {
        ip22_config_t cfg = {
            .prom = s_prom, .cache_mem = s_indy_cache, .nvram = s_nvram,
            .log = machine_log, .serial_tx = serial_tx, .time_now = host_time,
        };
        sgi_storage_bus(cfg.scsi);
        if (!sgi_storage_path(SGI_DRIVE_FLOPPY_0)) {
            cfg.scsi[sgi_storage_id(SGI_DRIVE_FLOPPY_0)] = NULL;
        }
        if (!ip22_memory_banks(settings.ram_mb, cfg.bank_mb)) {
            emu_set_message("No Indy has that much memory.");
            return false;
        }
        memset(s_ram, 0, 128u << 20);
        size_t off = 0;
        for (int i = 0; i < IP22_BANKS; i++) {
            if (cfg.bank_mb[i]) {
                cfg.bank_ram[i] = s_ram + off;
                off += (size_t)cfg.bank_mb[i] << 20;
            }
        }
        nvram_load();
        nvram_console(settings.gfx != 0);
        if (settings.gfx) {
            newport_init(s_newport, s_newport_fb);
            cfg.gfx = s_newport;
        }
        term_init(&s_term, 1024, 768, 0xC618, 0x0000);
        if (settings.net) {
            net_start();
            if (s_net) {
                cfg.net_send = net_send;
                cfg.net_buf = s_net_buf;
            }
        } else {
            net_stop();
        }
        ip22_init(s_indy, &cfg);
        s_frame_rem = 0;
        s_running = true;
#if EMUDBG_ENABLED
        s_dbg_cpu = (emudbg_cpu_t){ .name = "R4600", .arch = &emudbg_arch_mips, .core = &s_indy->cpu,
                                    .peek = dbg_peek, .poke = dbg_poke, .ctx = s_indy };
        emudbg_set_machine(&s_dbg_machine);
#endif
        s_show_gfx = false;
        show(true);
        EMU_LOGI(TAG, "%s, %u MB (banks %u, %u, %u, %u MB), boot PROM %s: %s", m->name, (unsigned)settings.ram_mb,
                 cfg.bank_mb[0], cfg.bank_mb[1], cfg.bank_mb[2], cfg.bank_mb[3], s_prom_file,
                 s_prom_known ? s_prom_known->banner : "a dump not known");
        return true;
    }
    ip12_config_t cfg = { .model = settings.model, .prom = s_prom, .cache_mem = s_cache, .sram = s_sram, .nvram = s_nvram,
                          .log = machine_log, .serial_tx = serial_tx, .time_now = host_time,
                          .dsp = s_dsp, .audio_buf = s_dsp_audio, .dsp_ops = s_dsp_ops };
    sgi_storage_bus(cfg.scsi);
    /* The IP20 PROM treats an empty removable direct-access target
     * as the first hard disk, then faults while building its ARCS tree.
     * Configure the optional floppy at power-on only with media present. */
    if (settings.model == SGI_INDIGO_R4000 && !sgi_storage_path(SGI_DRIVE_FLOPPY_0)) {
        cfg.scsi[sgi_storage_id(SGI_DRIVE_FLOPPY_0)] = NULL;
    }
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
    nvram_console(settings.gfx != 0);
    if (settings.gfx) {
        lg1_init(s_gfx, s_gfx_mem, machine_log, NULL);
        if (s_gfx_frames) {
            lg1_frames(s_gfx, s_gfx_frames);            /* (the presenter's thread shows each retrace's copy) */
        }
        cfg.gfx = s_gfx;
    }
    term_init(&s_term, 1024, 768, 0xC618, 0x0000);
    if (settings.net) {
        net_start();
        if (s_net) {
            cfg.net_send = net_send;
            cfg.net_buf = s_net_buf;
        }
    } else {
        net_stop();
    }
    ip12_init(s_mach, &cfg);
    s_frame_rem = 0;
    s_running = true;
#if EMUDBG_ENABLED
    s_dbg_cpu = (emudbg_cpu_t){ .name = s_mach->cpu.model.mips3 ? "R4000" : "R3000A", .arch = &emudbg_arch_mips, .core = &s_mach->cpu,
                                .peek = dbg_peek, .poke = dbg_poke, .ctx = s_mach };
    emudbg_set_machine(&s_dbg_machine);
#endif
    s_show_gfx = false;
    show(true);
    EMU_LOGI(TAG, "%s, %u MB (banks %u, %u, %u MB), boot PROM %s: %s", m->name, (unsigned)settings.ram_mb,
             cfg.bank_mb[0], cfg.bank_mb[1], cfg.bank_mb[2], s_prom_file,
             s_prom_known ? s_prom_known->banner : "a dump not known");
    return true;
}

static void reset(void)
{
    if (s_running) {
        if (s_is_indy) ip22_reset(s_indy);
        else ip12_reset(s_mach, IP12_RESET_SYSRESET);
    }
}

/* ---- Sound: the DSP56001's (ip12_audio_render(): IRIX's audio, the PROM's
 * chime) with the keyboard's beeper (sgikbd_sound(): its beeps and clicks)
 * added, 48000 stereo frames a second, a frame's share at a time ---- */

#define SGI_AUDIO_HZ    48000

static int16_t s_frame_audio[2 * 1024];
static int16_t s_beeper[1024];
static int s_frame_audio_n, s_frame_audio_pos;
static unsigned s_audio_rem;
static sgikbd_voice_t s_kbd_voice;

static void audio_frame(uint64_t t0_us)
{
    s_audio_rem += SGI_AUDIO_HZ;
    int n = (int)(s_audio_rem / 60);
    s_audio_rem %= 60;
    ip12_audio_render(s_mach, s_frame_audio, n);
    memset(s_beeper, 0, sizeof(s_beeper));
    sgikbd_sound(&s_mach->kbd, &s_kbd_voice, s_beeper, n, SGI_AUDIO_HZ, t0_us);
    for (int i = 0; i < 2 * n; i++) {
        int v = s_frame_audio[i] + s_beeper[i >> 1];
        s_frame_audio[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    s_frame_audio_n = n;
    s_frame_audio_pos = 0;
}

static int sgi_audio_render(int16_t *dst, int frames)
{
    int n = s_frame_audio_n - s_frame_audio_pos;
    n = n < frames ? n : frames;
    memcpy(dst, s_frame_audio + 2 * s_frame_audio_pos, (size_t)n * 4);
    s_frame_audio_pos += n;
    return n;
}

/* A frame of the 60 Hz screen: the CPU's clocks in it */
static void run_frame(void)
{
    if (!s_running) {
        return;
    }
    uint32_t hz = s_is_indy ? s_indy->info->cpu_hz : s_mach->info->cpu_hz;
    uint64_t clocks = (hz + s_frame_rem) / 60;
    s_frame_rem = (hz + s_frame_rem) % 60;
    type_drain();
    input_drain();
    sgi_storage_poll((uint64_t)mono_us());
    net_poll();
    if (s_is_indy) {
        ip22_run(s_indy, s_indy->cpu.clk + clocks);
        s_frame_audio_n = 0;
        s_frame_audio_pos = 0;
    } else {
        uint64_t t0_us = s_mach->cpu.clk / s_mach->clk_us;
        ip12_run(s_mach, s_mach->cpu.clk + clocks);
        audio_frame(t0_us);
    }
}

/* 1024 x 768 at 60 Hz (LG1 / terminal), or 1280 x 1024 (Newport XL24) */
static void screen_mode(emu_screen_t *mode)
{
    if (s_is_indy && s_show_gfx) {
        mode->width = NEWPORT_WIDTH;
        mode->height = NEWPORT_HEIGHT;
    } else {
        mode->width = 1024;
        mode->height = 768;
    }
    mode->hz = 60;
}

static uint32_t screen_signature(void)
{
    if (s_show_gfx) {
        return s_is_indy ? newport_signature(s_newport) : lg1_signature(s_gfx);
    }
    return term_signature(&s_term) ^ 0x9E3779B9u;
}

static void render_line(int y, uint16_t *dst)
{
    if (s_show_gfx) {
        if (s_is_indy) newport_render_line(s_newport, y, dst);
        else lg1_render_line(s_gfx, y, dst);
    } else {
        term_render_line(&s_term, y, dst);
    }
}

/* LG1/Newport rows by their changes; the terminal's all at once */
static uint32_t line_key(int y)
{
    if (s_show_gfx) {
        return s_is_indy ? newport_line_key(s_newport, y) : lg1_line_key(s_gfx, y);
    }
    return term_signature(&s_term) ^ 0x9E3779B9u;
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

enum { CHOICE_MODEL, CHOICE_MEMORY, CHOICE_GRAPHICS, CHOICE_NETWORK, CHOICES };

static const char *const model_names[] = { "Indigo R3000", "Indigo R4000", "Indy (IP24)", "" };
static const char *const default_names[] = { "-", "" };
static const char *const graphics_names[] = { "None\nserial terminal", "LG1\n1024 x 768, 8 bits", "" };
static const char *const indy_graphics_names[] = { "None\nserial terminal", "Newport XL24\n1280 x 1024, 24 bits", "" };
static const char *const network_names[] = { "Off", "On\nNAT, telnet 2323", "" };

static int network_get(void)
{
    return settings.net;
}

static void network_set(int i)
{
    if (i >= 0 && i <= 1 && i != settings.net) {
        settings.net = (uint8_t)i;
        settings_save();
    }
}

static int graphics_get(void)
{
    return settings.gfx;
}

static void graphics_set(int i)
{
    if (i >= 0 && i <= 1 && i != settings.gfx) {
        settings.gfx = (uint8_t)i;
        settings_save();
    }
}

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
    if (i == CHOICE_GRAPHICS) {
        return settings.model == SGI_INDY ? indy_graphics_names : graphics_names;
    }
    return NULL;
}

static const emu_choice_t choices[CHOICES] = {
    { "Model", model_names, model_get, model_set, false },
    { "Memory", default_names, memory_get, memory_set, false },
    { "Graphics", graphics_names, graphics_get, graphics_set, false },
    { "Network", network_names, network_get, network_set, false },
};

/* ---- Status ---- */

static uint64_t s_insns_before;
static uint32_t s_mips_x100;

static void every_second(void)
{
    if (s_running) {
        uint64_t n = s_is_indy ? s_indy->cpu.insns : s_mach->cpu.insns;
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
        const wd33c93_t *wd = s_is_indy ? &s_indy->scsi : &s_mach->scsi;
        bool light = s_running && wd->connected && wd->t == t;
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
    if (settings.model == SGI_INDY) {
        snprintf(text, sizeof(text), "%s (%s): %s, %u MB, %s", m->name, m->board, m->cpu,
                 (unsigned)settings.ram_mb, settings.gfx ? "Newport XL24 graphics" : "no graphics");
    } else {
        snprintf(text, sizeof(text), "%s (%s): %s, %u MB, %s, audio: the DSP56001 %s at %u Hz", m->name, m->board,
                 m->cpu, (unsigned)settings.ram_mb, settings.gfx ? "LG1 graphics" : "no graphics",
                 !s_running ? "stopped" : s_dsp->in_reset ? "held in reset" : "running",
                 s_running ? ip12_audio_rate(s_mach) : 0);
    }
    emu_json_row(j, "System", text);
    if (s_running && s_net) {
        usernet_stats_t ns;
        usernet_stats(s_net, &ns);
        int k = snprintf(text, sizeof(text), "NAT 192.0.2.0/24, gateway 192.0.2.2 (this computer); IRIX ");
        if (ns.guest_seen) {
            k += snprintf(text + k, sizeof(text) - (size_t)k, "%u.%u.%u.%u", (unsigned)(ns.guest_ip >> 24),
                          (unsigned)((ns.guest_ip >> 16) & 255), (unsigned)((ns.guest_ip >> 8) & 255),
                          (unsigned)(ns.guest_ip & 255));
        } else {
            k += snprintf(text + k, sizeof(text) - (size_t)k, "not seen yet");
        }
        k += snprintf(text + k, sizeof(text) - (size_t)k, "; %u TCP connections (%u so far), %u UDP flows; "
                      "frames %u in, %u out", (unsigned)ns.tcp_open, (unsigned)ns.tcp_total, (unsigned)ns.udp_open,
                      (unsigned)ns.frames_in, (unsigned)ns.frames_out);
        for (int i = 0; i < s_net_cfg.nfwd && k < (int)sizeof(text) - 40; i++) {
            k += snprintf(text + k, sizeof(text) - (size_t)k, "%s127.0.0.1:%u &rarr; %u", i ? ", " : "; ",
                          (unsigned)s_net_cfg.fwd[i].host_port, (unsigned)s_net_cfg.fwd[i].guest_port);
        }
        emu_json_row(j, "Network", text);
    } else if (s_running) {
        emu_json_row(j, "Network", settings.net ? "On, but usernet couldn't start (the log says why)" : "Off: nothing on the Ethernet");
    }
    if (s_running && settings.gfx) {
        if (s_is_indy) {
            snprintf(text, sizeof(text), "Newport XL24: video %s, %u REX3 commands, %llu pixels drawn; showing %s",
                     newport_video_on(s_newport) ? "on" : "off", (unsigned)s_newport->draws,
                     (unsigned long long)s_newport->pixels, s_show_gfx ? "its screen" : "the serial terminal (V)");
        } else {
            snprintf(text, sizeof(text), "LG1: video %s, %u REX commands, %u pixels drawn; showing %s",
                     lg1_video_on(s_gfx) ? "on" : "off", (unsigned)s_gfx->draws, (unsigned)s_gfx->pixels,
                     s_show_gfx ? "its screen" : "the serial terminal (V)");
        }
        emu_json_row(j, "Graphics", text);
    }
    if (s_running && !s_is_indy) {
        const sgikbd_t *k = &s_mach->kbd;
        snprintf(text, sizeof(text), "lights %s%s%s, auto-repeat %s, click %s, %u beeps; keys go to %s",
                 (k->lights & 1) ? "NUM " : "", (k->lights & 2) ? "CAPS " : "", (k->lights & 4) ? "SCROLL " : "",
                 k->autorepeat ? "on" : "off", k->click ? "on" : "off", (unsigned)k->beeps,
                 s_show_gfx ? "the Indigo's keyboard" : "serial port 1");
        emu_json_row(j, "Keyboard", text);
    }
    uint32_t free_kb, total_kb, user_kb;
    if (s_running && !s_is_indy && sgi_storage_irix_memory(s_mach, &free_kb, &total_kb, &user_kb)) {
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
        const mips_t *c = s_is_indy ? &s_indy->cpu : &s_mach->cpu;
        uint64_t resets = s_is_indy ? s_indy->resets : s_mach->resets;
        snprintf(text, sizeof(text), "PC %08X, Status %08X; %u.%02u million instructions a second, %llu resets%s",
                 (unsigned)c->pc, (unsigned)c->status, (unsigned)(s_mips_x100 / 100),
                 (unsigned)(s_mips_x100 % 100), (unsigned long long)resets,
                 s_is_indy ? "" : (ip12_led(s_mach) ? ", console LED on" : ", console LED off"));
        emu_json_row(j, "CPU", text);
    }
}

static void console_info(char *buf, size_t len)
{
    const mips_t *c = s_is_indy ? &s_indy->cpu : &s_mach->cpu;
    uint64_t resets = s_is_indy ? s_indy->resets : s_mach->resets;
    snprintf(buf, len, "PC %08X insns %llu MIPS %u.%02u resets %llu", s_running ? (unsigned)c->pc : 0,
             s_running ? (unsigned long long)c->insns : 0ull, (unsigned)(s_mips_x100 / 100),
             (unsigned)(s_mips_x100 % 100), s_running ? (unsigned long long)resets : 0ull);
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
    .line_key = line_key,
    .hid_key = hid_key,
    .hid_mouse = hid_mouse,
    .choices = choices,
    .choice_count = CHOICES,
    .choice_names = choice_names,
    .disks = &disks,
    .status = status,
    .console_info = console_info,
    .console_command = console_command,
    .typing = typing,
    .every_second = every_second,
    .audio_hz = SGI_AUDIO_HZ,
    .audio_render = sgi_audio_render,
};

int main(int argc, char **argv)
{
    disks_sizes();
    return emu_main(&machine, argc, argv);
}
