/*
 * Retro Plus: Genesis core, on gwenesis (bzhxx, GPL-3.0-or-later) with the CPUs and sound chips
 * replaced (see components/gwenesis/PROVENANCE.md).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gwenesis runs a frame line by line: the 68000 and the Z80 each run to the end of the line, the
 * VDP draws it as 8-bit color indexes, and the two sound chips catch up whenever a CPU writes
 * to them. The YM2612 and the PSG make 53.2 kHz mono samples; this file mixes them and turns
 * them into 32 kHz stereo for the player. frame() turns the indexes into RGB565 through the
 * VDP's palette.
 *
 * The YM2612 only keeps its timers running during the frame and records what the CPUs write to
 * it (its deferred mode); post_frame() makes the frame's FM sound from that record and mixes it,
 * on the other CPU core while the next frame is emulated when the player runs it there. So
 * audio() returns the sound of the frame post_frame() last finished.
 *
 * Save RAM: the cartridge header says where it is ("RA" at $1B0); a game without one gets 64 KB
 * at $200000 if its ROM is 2 MB or less, as on most emulators. The save file is written only
 * once the game has written to it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* gwenesis first: its headers have names the player's headers would otherwise shadow */
#include "gwenesis.h"

#include "plus_core.h"
#include "plus_util.h"

#define IDX_W 320
#define IDX_H 240
#define IDX_PAD 64                      /* the VDP clears 32 bytes before a line in 256-pixel mode */
#define ROM_SPACE 0x800000              /* the 68000 reads cartridge space up to $7FFFFF unchecked */
#define ROM_MAX (4 * 1024 * 1024)
#define SRAM_SIZE 0x10000
#define IN_RATE_NTSC 53214              /* 53693175 Hz / 1009 */
#define IN_RATE_PAL 52729               /* 53203424 Hz / 1009 */
#define OUT_MAX (PLUS_SAMPLE_RATE / 49 + 4)

/* What gwenesis expects from the program around it */
int system_clock;
int scan_line;
#define YM_BUFFER_LEN 1100              /* samples a frame: 888 NTSC, 1061 PAL (313 lines) */
int16_t gwenesis_ym2612_buffer[YM_BUFFER_LEN];
int ym2612_index;
int ym2612_clock;
extern unsigned char *VRAM;
extern unsigned char gwenesis_vdp_regs[];
extern unsigned short gwenesis_vdp_status;
extern unsigned short CRAM565[];
extern int screen_width, screen_height;
extern int hint_pending;
extern unsigned char *ROM_DATA;

void gwenesis_io_get_buttons(void)
{
    /* the buttons are set once a frame, in md_run_frame() */
}

/* No save states in Retro Plus: gwenesis's save-state calls get these empty answers. */
SaveState *saveGwenesisStateOpenForRead(const char *fileName) { (void)fileName; return NULL; }
SaveState *saveGwenesisStateOpenForWrite(const char *fileName) { (void)fileName; return NULL; }
int saveGwenesisStateGet(SaveState *state, const char *tagName) { (void)state; (void)tagName; return 0; }
void saveGwenesisStateSet(SaveState *state, const char *tagName, int value) { (void)state; (void)tagName; (void)value; }
void saveGwenesisStateGetBuffer(SaveState *state, const char *tagName, void *buffer, int length)
{
    (void)state; (void)tagName; (void)buffer; (void)length;
}
void saveGwenesisStateSetBuffer(SaveState *state, const char *tagName, void *buffer, int length)
{
    (void)state; (void)tagName; (void)buffer; (void)length;
}

static bool s_open;
static uint8_t *s_rom;
static size_t s_rom_size;
/* The VDP's 8-bit pictures, IDX_PAD bytes in: it draws into one while frame() converts the other,
   possibly on the other CPU core (parallel_frame) */
static uint8_t *s_idx_mem[2];
static uint8_t *s_idx[2];
static int s_back;                      /* the one the VDP draws into */
static int s_ready;                     /* the last one finished */
static int s_ready_w, s_ready_h;
static uint16_t s_pal[2][CRAM_MAX_SIZE * 4];    /* each picture's palette, as at its last line */
static uint16_t *s_rgb;
static bool s_drawn;                    /* s_ready holds a picture frame() has not converted */
static plus_frame_t s_frame;
#define YM_WRITES_MAX 8192              /* YM2612 writes a frame: sample playback writes thousands */
#define PSG_WRITES_MAX 4096

/* What post_frame() needs from a frame: two, one for the frame being emulated */
typedef struct {
    const ym2612_frame_t *ym;           /* the YM2612's record */
    const gwenesis_sn76489_frame_t *psg;    /* the PSG's */
    int n;                              /* input samples */
    int in_rate;                        /* their rate */
} sound_job_t;
static sound_job_t s_job[2];
static int s_job_cur;                   /* the one run_frame() fills */
static bool s_job_pending;              /* the other holds a frame post_frame() has not done */

static int16_t *s_snd[2];               /* 32 kHz stereo, interleaved: audio() hands out one */
static int s_snd_frames[2];
static int s_snd_ready;                 /* the one post_frame() finished last */
static uint32_t s_lost;                 /* sound chip writes dropped from full records */
static uint32_t s_post_us;
static uint32_t s_phase;                /* resampler position in the frame's input, 16.16 */
static int s_prev;                      /* the previous frame's last input sample */
static uint8_t *s_sram;
static char s_save[256];
static uint32_t s_save_crc;
static bool s_save_failed;
static bool s_sram_header;
static uint32_t s_frames;
static uint32_t s_conv_us;
static uint32_t s_m68k_us, s_z80_us, s_vdp_us, s_end_us;     /* the last frame's parts */
static uint32_t s_crc;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static bool is_pal(void)
{
    return (gwenesis_vdp_regs[1] & 0x08) != 0;
}

static void md_close(void);

/* The save RAM's bytes in the save file: from its first address to its last, within 64 KB. */
static void sram_span(uint8_t **p, size_t *n)
{
    unsigned off = gwenesis_sram_start & 0xFFFF;
    size_t len = gwenesis_sram_end >= gwenesis_sram_start ? gwenesis_sram_end - gwenesis_sram_start + 1 : 0;
    if (len > SRAM_SIZE - off) {
        len = SRAM_SIZE - off;
    }
    *p = s_sram + off;
    *n = len;
}

static bool md_open(const char *path, const char *save_path, char *err, size_t errlen)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errlen, "The file cannot be read");
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0x200 || size > ROM_MAX + 512) {
        fclose(f);
        if (size > ROM_MAX + 512) {
            snprintf(err, errlen, "Games over 4 MB are not supported");
        } else {
            snprintf(err, errlen, "Not a Genesis game (size %ld)", size);
        }
        return false;
    }
    s_rom = malloc(ROM_SPACE);          /* PSRAM: far too big for internal RAM */
    s_idx_mem[0] = plus_alloc_fast(IDX_W * IDX_H + 2 * IDX_PAD);
    s_idx_mem[1] = plus_alloc_fast(IDX_W * IDX_H + 2 * IDX_PAD);
    s_rgb = plus_alloc_pixels(IDX_W * IDX_H * 2);
    VRAM = plus_alloc_fast(VRAM_MAX_SIZE);
    s_sram = malloc(SRAM_SIZE);
    s_snd[0] = calloc(OUT_MAX * 2, sizeof(int16_t));
    s_snd[1] = calloc(OUT_MAX * 2, sizeof(int16_t));
    if (!s_rom || !s_idx_mem[0] || !s_idx_mem[1] || !s_rgb || !VRAM || !s_sram || !s_snd[0] || !s_snd[1]) {
        fclose(f);
        snprintf(err, errlen, "Not enough memory");
        md_close();
        return false;
    }
    memset(s_rom, 0, ROM_SPACE);
    size_t got = fread(s_rom, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        snprintf(err, errlen, "The file cannot be read");
        md_close();
        return false;
    }
    s_rom_size = (size_t)size;
    s_idx[0] = s_idx_mem[0] + IDX_PAD;
    s_idx[1] = s_idx_mem[1] + IDX_PAD;
    s_back = 0;
    s_ready = 1;

    /* The interleaved .smd layout: a 512-byte header, then 16 KB blocks holding the odd bytes of
       their part of the ROM, then the even bytes. Made plain here, before anything reads it. */
    if (s_rom[1] == 0x03 && s_rom[8] == 0xAA && s_rom[9] == 0xBB && (s_rom_size - 512) % 0x4000 == 0) {
        s_rom_size -= 512;
        memmove(s_rom, s_rom + 512, s_rom_size);
        memset(s_rom + s_rom_size, 0, 512);
        uint8_t *block = malloc(0x4000);
        if (!block) {
            snprintf(err, errlen, "Not enough memory");
            md_close();
            return false;
        }
        for (size_t i = 0; i < s_rom_size; i += 0x4000) {
            memcpy(block, s_rom + i, 0x4000);
            for (size_t j = 0; j < 0x2000; j++) {
                s_rom[i + 2 * j] = block[0x2000 + j];
                s_rom[i + 2 * j + 1] = block[j];
            }
        }
        free(block);
    }

    /* A Genesis cartridge says SEGA at $100 */
    if (memcmp(s_rom + 0x100, "SEGA", 4) != 0 && memcmp(s_rom + 0x101, "SEGA", 4) != 0) {
        snprintf(err, errlen, "Not a Genesis game (no cartridge header)");
        md_close();
        return false;
    }
    s_crc = plus_crc32(0, s_rom, s_rom_size);

    /* Save RAM, from the header before gwenesis byte-swaps the ROM */
    memset(s_sram, 0xFF, SRAM_SIZE);
    size_t rom_bytes = s_rom_size;
    uint32_t start = 0x200000, end = 0x20FFFF;
    s_sram_header = s_rom[0x1B0] == 'R' && s_rom[0x1B1] == 'A';
    if (s_sram_header) {
        uint32_t hs = be32(s_rom + 0x1B4), he = be32(s_rom + 0x1B8);
        if (hs < he && hs >= 0x200000 && he < 0x400000) {
            start = hs;
            end = he;
        }
    }

    load_cartridge(s_rom, s_rom_size);
    power_on();
    reset_emulation();
    if (!YM2612SetDeferred(YM_WRITES_MAX) || !gwenesis_SN76489_SetDeferred(PSG_WRITES_MAX)) {
        snprintf(err, errlen, "Not enough memory");
        md_close();
        return false;
    }

    gwenesis_sram = s_sram;
    gwenesis_sram_start = start & ~1u;  /* odd-byte save RAM: keep the even byte addressable too */
    gwenesis_sram_end = end;
    gwenesis_sram_written = 0;
    gwenesis_sram_switchable = rom_bytes > 0x200000;
    gwenesis_sram_on = !gwenesis_sram_switchable;

    snprintf(s_save, sizeof(s_save), "%s", save_path ? save_path : "");
    s_save_failed = false;
    if (s_save[0]) {
        f = fopen(s_save, "rb");
        if (f) {
            uint8_t *p;
            size_t n;
            sram_span(&p, &n);
            if (fread(p, 1, n, f) < n) {
                /* a shorter save file: the rest of the save RAM stays $FF */
            }
            fclose(f);
        }
    }
    s_save_crc = plus_crc32(0, s_sram, SRAM_SIZE);

    s_open = true;
    s_frames = 0;
    __atomic_store_n(&s_drawn, false, __ATOMIC_RELEASE);
    s_phase = 0;
    s_prev = 0;
    s_job_cur = 0;
    __atomic_store_n(&s_job_pending, false, __ATOMIC_RELEASE);
    s_snd_ready = 0;
    s_snd_frames[0] = s_snd_frames[1] = 0;
    s_lost = 0;
    s_frame = (plus_frame_t){.pixels = s_rgb, .w = 320, .h = 224, .stride = IDX_W};
    return true;
}

static void set_buttons(uint32_t pad)
{
    /* Keyboard Z, X, C (touch left to right) are the Genesis A, B, C */
    static const struct { uint32_t bit; int button; } map[] = {
        {PAD_UP, GW_PAD_UP}, {PAD_DOWN, GW_PAD_DOWN}, {PAD_LEFT, GW_PAD_LEFT}, {PAD_RIGHT, GW_PAD_RIGHT},
        {PAD_B, GW_PAD_A}, {PAD_A, GW_PAD_B}, {PAD_C, GW_PAD_C}, {PAD_START, GW_PAD_S},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (pad & map[i].bit) {
            gwenesis_io_pad_press_button(0, map[i].button);
        } else {
            gwenesis_io_pad_release_button(0, map[i].button);
        }
    }
}

/* Mix the frame's FM and PSG samples and resample them to the player's rate. */
static int mix(const sound_job_t *j, int16_t *snd)
{
    int n = j->n;
    if (n <= 0) {
        return 0;
    }
    const int16_t *fm = gwenesis_ym2612_buffer, *psg = gwenesis_sn76489_buffer;
    uint32_t step = (uint32_t)(((uint64_t)j->in_rate << 16) / PLUS_SAMPLE_RATE);
    int out = 0;
    uint32_t p = s_phase;
    while ((int)(p >> 16) < n && out < OUT_MAX) {
        int i = (int)(p >> 16);
        int frac = (int)(p & 0xFFFF);
        int a = i ? fm[i - 1] + psg[i - 1] : s_prev;
        int b = fm[i] + psg[i];
        int v = a + (int)(((int64_t)(b - a) * frac) >> 16);
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        snd[2 * out] = (int16_t)v;
        snd[2 * out + 1] = (int16_t)v;
        out++;
        p += step;
    }
    s_phase = p - ((uint32_t)n << 16);
    if ((int32_t)s_phase < 0) {
        s_phase = 0;
    }
    s_prev = fm[n - 1] + psg[n - 1];
    return out;
}

/* The sound of the frame run_frame() finished last: both chips' samples from their records,
   mixed. Runs on the other CPU core when the player has one for it (parallel_frame). */
static void md_post_frame(void)
{
    if (!s_open || !__atomic_load_n(&s_job_pending, __ATOMIC_ACQUIRE)) {
        return;
    }
    int64_t t0 = plus_time_us();
    const sound_job_t *j = &s_job[s_job_cur ^ 1];
    YM2612Synth(j->ym, gwenesis_ym2612_buffer);
    gwenesis_SN76489_Synth(j->psg, gwenesis_sn76489_buffer);
    int k = s_snd_ready ^ 1;
    s_snd_frames[k] = mix(j, s_snd[k]);
    s_lost += (uint32_t)(j->ym->lost + j->psg->lost);
    s_snd_ready = k;
    __atomic_store_n(&s_job_pending, false, __ATOMIC_RELEASE);
    s_post_us = (uint32_t)(plus_time_us() - t0);
}

static void md_run_frame(uint32_t pad, bool draw)
{
    set_buttons(pad);

    int lines_per_frame = is_pal() ? LINES_PER_FRAME_PAL : LINES_PER_FRAME_NTSC;
    int hint_counter = gwenesis_vdp_regs[10];
    screen_width = REG12_MODE_H40 ? 320 : 256;
    screen_height = is_pal() ? 240 : 224;
    gwenesis_vdp_set_buffer((unsigned short *)s_idx[s_back]);
    gwenesis_vdp_render_config();

    system_clock = 0;
    zclk = 0;
    ym2612_clock = 0;
    ym2612_index = 0;
    YM2612BeginFrame();
    gwenesis_SN76489_BeginFrame();
    sn76489_clock = 0;
    sn76489_index = 0;
    scan_line = 0;

    int64_t t_m68k = 0, t_z80 = 0, t_vdp = 0;
    int64_t ta = plus_time_us();
    while (scan_line < lines_per_frame) {
        m68k_run(system_clock + VDP_CYCLES_PER_LINE);
        int64_t tb = plus_time_us();
        z80_run(system_clock + VDP_CYCLES_PER_LINE);
        int64_t tc = plus_time_us();
        t_m68k += tb - ta;
        t_z80 += tc - tb;
        ta = tc;

        if (draw && scan_line < screen_height) {
            gwenesis_vdp_render_line(scan_line);
            ta = plus_time_us();
            t_vdp += ta - tc;
        }

        /* the line counter interrupt reloads on these lines */
        if (scan_line == 0 || scan_line > screen_height) {
            hint_counter = REG10_LINE_COUNTER;
        }
        if (--hint_counter < 0) {
            if (REG0_LINE_INTERRUPT != 0 && scan_line <= screen_height) {
                hint_pending = 1;
                if ((gwenesis_vdp_status & STATUS_VIRQPENDING) == 0) {
                    m68k_update_irq(4);
                }
            }
            hint_counter = REG10_LINE_COUNTER;
        }

        scan_line++;

        /* vertical blank starts at the end of the last line shown */
        if (scan_line == screen_height) {
            if (draw) {
                /* the palette the picture was drawn with: games change it during the blank */
                memcpy(s_pal[s_back], CRAM565, sizeof(s_pal[0]));
            }
            if (REG1_VBLANK_INTERRUPT != 0) {
                gwenesis_vdp_status |= STATUS_VIRQPENDING;
                m68k_set_irq(6);
            }
            z80_irq_line(1);
        }
        if (scan_line == screen_height + 1) {
            z80_irq_line(0);
        }

        system_clock += VDP_CYCLES_PER_LINE;
    }

    /* the sound chips catch up to the end of the frame */
    gwenesis_SN76489_run(system_clock);
    ym2612_run(system_clock);
    m68k_rebase(system_clock);

    /* what post_frame() needs, in the job run_frame() does not fill next */
    sound_job_t *j = &s_job[s_job_cur];
    j->ym = YM2612EndFrame();
    j->psg = gwenesis_SN76489_EndFrame();
    j->n = ym2612_index < sn76489_index ? ym2612_index : sn76489_index;
    if (j->n > YM_BUFFER_LEN) {
        j->n = YM_BUFFER_LEN;
    }
    j->in_rate = is_pal() ? IN_RATE_PAL : IN_RATE_NTSC;
    s_job_cur ^= 1;
    __atomic_store_n(&s_job_pending, true, __ATOMIC_RELEASE);

    s_m68k_us = (uint32_t)t_m68k;
    s_z80_us = (uint32_t)t_z80;
    if (draw) {
        s_vdp_us = (uint32_t)t_vdp;
    }
    s_end_us = (uint32_t)(plus_time_us() - ta);
    s_frames++;
    if (draw) {
        s_ready = s_back;
        s_ready_w = screen_width;
        s_ready_h = screen_height;
        s_back ^= 1;
        __atomic_store_n(&s_drawn, true, __ATOMIC_RELEASE);
    }
}

static const plus_frame_t *md_frame(void)
{
    if (s_open && __atomic_exchange_n(&s_drawn, false, __ATOMIC_ACQ_REL)) {
        int64_t t0 = plus_time_us();
        int w = s_ready_w, h = s_ready_h;
        const uint8_t *idx = s_idx[s_ready];
        const uint16_t *pal = s_pal[s_ready];
        /* four pixels at a time: lines and widths (256, 320) are multiples of 4, little-endian */
        for (int y = 0; y < h; y++) {
            const uint32_t *src = (const uint32_t *)(idx + y * IDX_W);
            uint32_t *dst = (uint32_t *)(s_rgb + y * IDX_W);
            for (int x = 0; x < w; x += 4) {
                uint32_t v = *src++;
                dst[0] = pal[v & 0xFF] | (uint32_t)pal[(v >> 8) & 0xFF] << 16;
                dst[1] = pal[(v >> 16) & 0xFF] | (uint32_t)pal[v >> 24] << 16;
                dst += 2;
            }
        }
        s_frame.w = w;
        s_frame.h = h;
        s_conv_us = (uint32_t)(plus_time_us() - t0);
    }
    return &s_frame;
}

static int md_audio(const int16_t **stereo)
{
    *stereo = s_snd[s_snd_ready];
    return s_snd_frames[s_snd_ready];
}

static float md_fps(void)
{
    /* 53693175 Hz / (3420 x 262), or 53203424 Hz / (3420 x 313) on PAL */
    return s_open && is_pal() ? 49.70f : 59.92f;
}

static void md_reset(void)
{
    if (s_open) {
        reset_emulation();
        __atomic_store_n(&s_job_pending, false, __ATOMIC_RELEASE);   /* its writes were for the old chip */
    }
}

static bool md_flush(void)
{
    if (!s_open || !s_save[0] || !gwenesis_sram_written) {
        return true;
    }
    uint32_t crc = plus_crc32(0, s_sram, SRAM_SIZE);
    if (crc == s_save_crc) {
        return !s_save_failed;
    }
    uint8_t *p;
    size_t n;
    sram_span(&p, &n);
    FILE *f = fopen(s_save, "wb");
    bool ok = f && fwrite(p, 1, n, f) == n;
    if (f && fclose(f) != 0) {
        ok = false;
    }
    s_save_failed = !ok;
    if (ok) {
        s_save_crc = crc;
    }
    return ok;
}

static void md_close(void)
{
    if (s_open) {
        md_flush();
        s_open = false;
    }
    gwenesis_sram = NULL;
    gwenesis_sram_on = 0;
    ROM_DATA = NULL;
    free(s_rom);
    s_rom = NULL;
    for (int i = 0; i < 2; i++) {
        free(s_idx_mem[i]);
        s_idx_mem[i] = NULL;
        s_idx[i] = NULL;
    }
    free(s_rgb);
    s_rgb = NULL;
    free(VRAM);
    VRAM = NULL;
    free(s_sram);
    s_sram = NULL;
    YM2612SetDeferred(0);
    gwenesis_SN76489_SetDeferred(0);
    for (int i = 0; i < 2; i++) {
        free(s_snd[i]);
        s_snd[i] = NULL;
        s_snd_frames[i] = 0;
    }
}

static int md_status(char *buf, size_t len)
{
    if (!s_open) {
        return snprintf(buf, len, "loaded=0");
    }
    return snprintf(buf, len,
                    "pal=%d h40=%d crc=%08X sram=%d sram_on=%d sram_written=%d frames=%u conv_us=%u m68k_us=%u "
                    "z80_us=%u vdp_us=%u end_us=%u post_us=%u lost=%u%s",
                    is_pal(), REG12_MODE_H40 ? 1 : 0, (unsigned)s_crc, s_sram_header ? 1 : 0, gwenesis_sram_on,
                    gwenesis_sram_written, (unsigned)s_frames, (unsigned)s_conv_us, (unsigned)s_m68k_us,
                    (unsigned)s_z80_us, (unsigned)s_vdp_us, (unsigned)s_end_us,
                    (unsigned)s_post_us, (unsigned)s_lost, s_save_failed ? " save=failed" : "");
}

const plus_core_t core_md = {
    .id = "md",
    .name = "Genesis",
    .exts = ".md .bin .gen .smd",
    .keys = "A (Z), B (X), C (C), Start",
    .buttons = 3,
    .parallel_frame = true,
    .open = md_open,
    .run_frame = md_run_frame,
    .post_frame = md_post_frame,
    .frame = md_frame,
    .audio = md_audio,
    .fps = md_fps,
    .reset = md_reset,
    .flush = md_flush,
    .close = md_close,
    .status = md_status,
};
