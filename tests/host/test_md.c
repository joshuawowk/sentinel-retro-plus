/*
 * Retro Plus: host test of the Genesis core against the generated test ROM.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Builds the ROMs with tools/testdata/md_testrom.py (the picture is described at the top of that
 * file), runs main/core_md.c through the plus_core interface and compares every pixel of the
 * frame with the picture computed here from that description and gwenesis's colour conversion
 * (gwenesis_vdp_mem.c: CRAM565). It also checks the sound of both chips, the Z80's interrupts,
 * the save RAM, the PAL mode and the refusals.
 *
 *   test_md REPO_ROOT [WORKDIR] [-v]       -v: keep gwenesis's log on stdout
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "plus_core.h"

/* gwenesis's sound buffers and Z80 RAM, read directly by the sound and Z80 checks */
extern int16_t gwenesis_ym2612_buffer[];
extern int ym2612_index;
extern int16_t gwenesis_sn76489_buffer[];
extern int sn76489_index;
extern unsigned char ZRAM[];

static FILE *out;
static int n_pass, n_fail;

static void report(bool ok, const char *name, const char *fmt, ...)
{
    if (ok) {
        n_pass++;
        fprintf(out, "PASS: %s\n", name);
        return;
    }
    n_fail++;
    fprintf(out, "FAIL: %s", name);
    if (fmt) {
        fputs(": ", out);
        va_list ap;
        va_start(ap, fmt);
        vfprintf(out, fmt, ap);
        va_end(ap);
    }
    fputc('\n', out);
}

/* ---- the picture, as documented in tools/testdata/md_testrom.py ---- */

typedef struct {
    int hs, vs;         /* plane B scroll */
    bool alt[3];        /* A, B, C held: alternate colours of palettes 0, 1, 2 */
    bool flag;          /* Start toggle: marker sprite and backdrop */
    int counter;        /* the save RAM byte at $200001, -1 for a ROM without the counter */
    bool alive;         /* the Z80 heartbeat sprite */
    bool pal;           /* 240 lines */
} scene_t;

/* CRAM entry n as (r, g, b), 0..7 each */
static void colour(int n, const scene_t *s, int rgb[3])
{
    int p = n >> 4, i = n & 15;
    rgb[0] = i & 7;
    rgb[1] = (i >> 3) + 2 * p;
    rgb[2] = (3 * i + 5 * p + 2) & 7;
    if (p < 3 && i >= 1 && i <= 4 && s->alt[p]) {
        for (int k = 0; k < 3; k++) {
            rgb[k] = 7 - rgb[k];
        }
    }
}

static uint16_t rgb565(int n, const scene_t *s)
{
    int c[3];
    colour(n, s, c);
    return (uint16_t)(c[0] << 13 | c[1] << 8 | c[2] << 2);
}

static int tile_pixel(int t, int x, int y)
{
    if (t >= 1 && t <= 4) return t;
    if (t == 5) return 5 + ((x & 1) | ((y & 1) << 1));
    if (t == 6) return ((x ^ y) & 1) ? 3 : 0;
    if (t >= 7 && t <= 10) return t + 2;
    if (t == 11) return y < 4 ? (x < 4 ? 13 : 14) : (x < 4 ? 15 : 0);
    return 0;
}

typedef struct { int x, y, w, h, tile, pal, pri, hf; } spr_t;

static const spr_t fixed_sprites[9] = {
    {40, 40, 1, 1, 7, 0, 0, 0},   {64, 40, 2, 2, 1, 1, 0, 0},   {100, 40, 4, 1, 7, 2, 0, 0},
    {150, 36, 2, 2, 11, 3, 0, 1}, {36, 140, 2, 1, 5, 0, 0, 0},  {40, 144, 2, 2, 7, 1, 0, 0},
    {236, 156, 2, 2, 6, 1, 0, 0}, {88, 104, 2, 2, 7, 2, 0, 0},  {40, 108, 1, 1, 9, 3, 1, 0},
};

static int nsprites(const scene_t *s, spr_t *list)
{
    int n = 0;
    for (int i = 0; i < 9; i++) {
        list[n++] = fixed_sprites[i];
    }
    for (int i = 0; i < 8; i++) {
        int on = s->counter >= 0 && ((s->counter >> (7 - i)) & 1);
        list[n++] = (spr_t){40 + 16 * i, 180, 1, 1, on ? 7 : 0, 0, 0, 0};
    }
    list[n++] = (spr_t){280, 40, 1, 1, s->flag ? 10 : 0, 1, 0, 0};
    list[n++] = (spr_t){280, 60, 1, 1, s->alive ? 9 : 0, 2, 0, 0};
    return n;
}

/* the CRAM entry shown at (x, y) */
static int entry_at(const scene_t *s, int x, int y)
{
    static const int b_tiles[8] = {1, 2, 3, 4, 6, 2, 3, 0};

    /* plane B */
    int X = ((x - s->hs) % 512 + 512) % 512, Y = ((y + s->vs) % 256 + 256) % 256;
    int br = Y >> 3, bc = X >> 3;
    int bi = tile_pixel(b_tiles[(br + bc) & 7], X & 7, Y & 7);
    int bpal = (br >> 1) & 3;
    bool bpri = (br == 20 || br == 21) && (bc == 30 || bc == 31);

    /* plane A */
    int ar = y >> 3, ac = x >> 3, ax = x & 7, ay = y & 7;
    int ai = 0, apal = 0;
    bool apri = false;
    if ((ar == 4 || ar == 5) && ac >= 4 && ac <= 11) {
        ai = tile_pixel(6, ax, ay);
        apal = 1;
    } else if ((ar == 8 || ar == 9) && ac >= 4 && ac <= 7) {
        int fl = ac - 4;
        ai = tile_pixel(11, (fl & 1) ? 7 - ax : ax, (fl & 2) ? 7 - ay : ay);
        apal = 2;
    } else if ((ar == 12 || ar == 13) && ac >= 4 && ac <= 11) {
        ai = tile_pixel(5, ax, ay);
        apal = 3;
        apri = true;
    }

    /* sprites: the lowest-numbered opaque pixel */
    spr_t list[20];
    int n = nsprites(s, list), si = 0, spal = 0;
    bool spri = false;
    for (int k = 0; k < n && !si; k++) {
        const spr_t *p = &list[k];
        if (x < p->x || x >= p->x + 8 * p->w || y < p->y || y >= p->y + 8 * p->h || p->tile == 0) {
            continue;
        }
        int col = (x - p->x) >> 3, row = (y - p->y) >> 3, px = (x - p->x) & 7, py = (y - p->y) & 7;
        if (p->hf) {
            col = p->w - 1 - col;
            px = 7 - px;
        }
        int idx = tile_pixel(p->tile + col * p->h + row, px, py);
        if (idx) {
            si = idx;
            spal = p->pal;
            spri = p->pri;
        }
    }

    int back = s->flag ? 0x3F : 0x00;
    if (si && spri) return spal * 16 + si;
    if (ai && apri) return apal * 16 + ai;
    if (bi && bpri) return bpal * 16 + bi;
    if (si) return spal * 16 + si;
    if (ai) return apal * 16 + ai;
    if (bi) return bpal * 16 + bi;
    return back;
}

static uint16_t expected(const scene_t *s, int x, int y)
{
    return rgb565(entry_at(s, x, y), s);
}

/* The model's own check: the entries it shows have distinct colours, so a wrong entry shows. */
static void model_distinct(const char *name, const scene_t *s)
{
    bool used[64] = {false};
    int h = s->pal ? 240 : 224;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < 320; x++) {
            used[entry_at(s, x, y)] = true;
        }
    }
    int clash = 0, shown = 0;
    for (int a = 0; a < 64; a++) {
        if (!used[a]) continue;
        shown++;
        for (int b = a + 1; b < 64; b++) {
            if (used[b] && rgb565(a, s) == rgb565(b, s)) clash++;
        }
    }
    report(shown >= 30 && clash == 0, name, "%d entries shown, %d pairs share a colour", shown, clash);
}

/* ---- helpers ---- */

static const plus_core_t *core = &core_md;
static char dir[512];

/* one frame as the player runs it without a second core: run_frame, then post_frame */
static void step(uint32_t pad, bool draw)
{
    core->run_frame(pad, draw);
    if (core->post_frame) {
        core->post_frame();
    }
}

static void frames(uint32_t pad, int n)
{
    while (n-- > 0) {
        step(pad, true);
    }
}

static bool compare(const char *name, const scene_t *s)
{
    const plus_frame_t *fr = core->frame();
    int w = 320, h = s->pal ? 240 : 224;
    if (!fr || fr->w != w || fr->h != h) {
        report(false, name, "frame is %dx%d, expected %dx%d", fr ? fr->w : 0, fr ? fr->h : 0, w, h);
        return false;
    }
    int bad = 0, shown = 0;
    char first[240] = "";
    for (int y = 0; y < fr->h; y++) {
        for (int x = 0; x < fr->w; x++) {
            uint16_t got = fr->pixels[y * fr->stride + x], want = expected(s, x, y);
            if (got != want) {
                if (shown < 4) {
                    size_t l = strlen(first);
                    snprintf(first + l, sizeof first - l, " (x=%d,y=%d: %04X want %04X)", x, y, got, want);
                    shown++;
                }
                bad++;
            }
        }
    }
    report(bad == 0, name, "%d of %d pixels differ, first:%s", bad, fr->w * fr->h, first);
    return bad == 0;
}

static bool make_rom(const char *file, const char *opts)
{
    char cmd[2200];
    snprintf(cmd, sizeof cmd, "python3 -I '%s/tools/testdata/md_testrom.py' -o '%s/%s' %s", getenv("RETRO_ROOT"), dir,
             file, opts);
    return system(cmd) == 0;
}

static void path(char *buf, size_t len, const char *file)
{
    snprintf(buf, len, "%s/%s", dir, file);
}

static bool open_rom(const char *file, const char *save, char *err, size_t errlen)
{
    char p[1024], sp[1024];
    path(p, sizeof p, file);
    if (save) {
        path(sp, sizeof sp, save);
    }
    return core->open(p, save ? sp : NULL, err, errlen);
}

static long file_size(const char *file, int *byte1)
{
    char p[1024];
    path(p, sizeof p, file);
    FILE *f = fopen(p, "rb");
    if (!f) {
        return -1;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 1, SEEK_SET);
    int b = fgetc(f);
    if (byte1) *byte1 = b;
    fclose(f);
    return n;
}

static void write_file(const char *file, const void *data, size_t len)
{
    char p[1024];
    path(p, sizeof p, file);
    FILE *f = fopen(p, "wb");
    if (f) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

static void press(uint32_t pad, int held)
{
    frames(pad, held);
    frames(0, 3);
}

/* sign changes of (x - mean) over the frame's samples */
static int crossings(const int16_t *buf, int n, long *energy)
{
    long sum = 0;
    for (int i = 0; i < n; i++) sum += buf[i];
    int mean = n ? (int)(sum / n) : 0;
    int c = 0, prev = 0;
    long e = 0;
    for (int i = 0; i < n; i++) {
        int v = buf[i] - mean;
        e += (long)v * v / 1024;
        int sg = v > 0 ? 1 : v < 0 ? -1 : 0;
        if (sg && prev && sg != prev) c++;
        if (sg) prev = sg;
    }
    if (energy) *energy = e;
    return c;
}

/* ---- the tests ---- */

static void test_model(void)
{
    scene_t s = {0, 0, {false, false, false}, false, 255, true, false};
    model_distinct("model: start picture, all counter bits: each entry shown has its own colour", &s);
    s.alt[0] = s.alt[1] = s.alt[2] = true;
    s.flag = true;
    s.hs = 77;
    s.vs = 200;
    model_distinct("model: alternate colours, toggle on, scrolled: each entry shown has its own colour", &s);
    /* the alternate colours differ from the normal ones */
    scene_t a = s, b = s;
    a.alt[0] = a.alt[1] = a.alt[2] = false;
    int same = 0;
    for (int p = 0; p < 3; p++)
        for (int i = 1; i <= 4; i++)
            if (rgb565(p * 16 + i, &a) == rgb565(p * 16 + i, &b)) same++;
    report(same == 0, "model: every alternate colour differs from its normal colour", "%d the same", same);
}

static void test_plain(void)
{
    char err[200] = "", st[400] = "";
    bool ok = open_rom("plain.md", "plain.srm", err, sizeof err);
    report(ok, "open plain ROM", "%s", err);
    if (!ok) {
        return;
    }
    scene_t s = {0, 0, {false, false, false}, false, -1, true, false};
    frames(0, 10);
    core->status(st, sizeof st);
    report(strstr(st, "pal=0 ") && strstr(st, "h40=1 "), "status: NTSC, 40 cells", "'%s'", st);
    report(strstr(st, "sram=0 ") && strstr(st, "sram_written=0"), "status: no save RAM in the header, none written",
           "'%s'", st);
    compare("start picture: every pixel (planes, palettes, flips, 19 sprites, priorities)", &s);
    report(core->frame()->stride == 320, "frame stride is 320", "%d", core->frame()->stride);

    /* the Z80 takes exactly one interrupt per frame (its handler counts them at $1F00) */
    int z0 = ZRAM[0x1F00];
    frames(0, 10);
    int z1 = ZRAM[0x1F00];
    report(((z1 - z0) & 0xFF) == 10, "Z80: one interrupt per frame (10 in 10 frames)", "%d", (z1 - z0) & 0xFF);
    report(ZRAM[0x1F01] != 0, "Z80: its main loop runs", "%d", ZRAM[0x1F01]);

    /* the three face buttons: player B -> Genesis A (palette 0), A -> B (palette 1), C -> C (2) */
    static const struct { uint32_t pad; int p; const char *name; } btn[3] = {
        {PAD_B, 0, "player B (keyboard Z) is Genesis A: palette 0 alternate, every pixel"},
        {PAD_A, 1, "player A (keyboard X) is Genesis B: palette 1 alternate, every pixel"},
        {PAD_C, 2, "player C (keyboard C) is Genesis C: palette 2 alternate, every pixel"},
    };
    for (int i = 0; i < 3; i++) {
        s.alt[btn[i].p] = true;
        frames(btn[i].pad, 3);
        compare(btn[i].name, &s);
        s.alt[btn[i].p] = false;
        frames(0, 2);
    }
    compare("buttons released: normal colours again, every pixel", &s);
    s.alt[0] = s.alt[1] = s.alt[2] = true;
    frames(PAD_A | PAD_B | PAD_C, 3);
    compare("all three held together, every pixel", &s);
    s.alt[0] = s.alt[1] = s.alt[2] = false;
    frames(PAD_SELECT, 3);
    compare("Select does nothing on a Genesis, every pixel", &s);

    /* scroll: right adds to hs, down subtracts from vs; what frame n read shows in frame n + 1 */
    frames(PAD_RIGHT, 37);
    frames(PAD_DOWN, 45);
    frames(0, 1);
    s.hs = 37;
    s.vs = -45 & 0xFF;
    compare("scroll right 37, down 45: every pixel", &s);
    frames(PAD_LEFT, 50);
    frames(PAD_UP, 5);
    frames(0, 1);
    s.hs = (37 - 50) & 0x1FF;
    s.vs = (s.vs + 5) & 0xFF;
    compare("left 50 (past 0), up 5: every pixel", &s);
    frames(PAD_RIGHT | PAD_UP, 300);
    frames(0, 1);
    s.hs = (s.hs + 300) & 0x1FF;
    s.vs = (s.vs + 300) & 0xFF;
    compare("right and up 300 (both wrap): every pixel", &s);

    /* Start: one toggle per press, however long it is held */
    s.flag = true;
    frames(PAD_START, 5);
    frames(0, 2);
    compare("Start held 5 frames toggles once: marker and backdrop, every pixel", &s);
    s.flag = false;
    press(PAD_START, 1);
    compare("second press toggles back, every pixel", &s);
    s.flag = true;
    press(PAD_START | PAD_B | PAD_RIGHT, 2);
    s.hs = (s.hs + 2) & 0x1FF;
    compare("third press with A and right held: toggle on, scrolled 2, every pixel", &s);
    report(core->flush(), "flush on a ROM without save RAM succeeds", NULL);
    report(file_size("plain.srm", NULL) < 0, "no save file for a ROM that never writes save RAM", NULL);

    /* sound: the chips' own output, one frame at a time */
    int ym_n = 0, psg_n = 0, ym_c = 0, psg_c = 0;
    long ym_e = 0, psg_e = 0;
    int min_n = 1 << 30, max_n = 0;
    long total = 0;
    int16_t lo = 32767, hi = -32768;
    for (int i = 0; i < 60; i++) {
        step(0, true);
        long e;
        ym_c += crossings(gwenesis_ym2612_buffer, ym2612_index, &e);
        ym_e += e;
        ym_n += ym2612_index;
        psg_c += crossings(gwenesis_sn76489_buffer, sn76489_index, &e);
        psg_e += e;
        psg_n += sn76489_index;
        const int16_t *snd = NULL;
        int n = core->audio(&snd);
        if (n < min_n) min_n = n;
        if (n > max_n) max_n = n;
        total += n;
        for (int k = 0; k < n * 2; k++) {
            if (snd[k] < lo) lo = snd[k];
            if (snd[k] > hi) hi = snd[k];
        }
    }
    report(ym_n >= 60 * 887 && ym_n <= 60 * 889, "YM2612: 888 samples a frame", "%d in 60 frames", ym_n);
    report(psg_n == ym_n, "PSG: as many samples as the YM2612", "%d vs %d", psg_n, ym_n);
    /* 60 frames are 60 / 59.92 s; a tone of f Hz crosses zero 2f times a second */
    double secs = 60.0 / 59.92;
    double ym_f = ym_c / 2.0 / secs, psg_f = psg_c / 2.0 / secs;
    report(ym_e > 1000 && ym_f > 860 && ym_f < 900, "YM2612: the Z80's tone, about 880 Hz", "%.1f Hz, energy %ld", ym_f,
           ym_e);
    report(psg_e > 1000 && psg_f > 430 && psg_f < 450, "PSG: the 68000's tone, about 440 Hz", "%.1f Hz, energy %ld",
           psg_f, psg_e);
    report(min_n >= 533 && max_n <= 535, "audio: about 32000/59.92 frames per run_frame", "%d..%d", min_n, max_n);
    report(total >= 31950 && total <= 32100, "audio: about 32000 frames in 60 run_frames", "%ld", total);
    report(lo < -500 && hi > 500, "audio: the mix swings", "%d..%d", lo, hi);
    float fps = core->fps();
    report(fps >= 59.85f && fps <= 59.99f, "fps 59.92", "%.4f", fps);

    /* frames run without drawing still run the program */
    step(PAD_LEFT, false);
    step(PAD_LEFT, false);
    frames(0, 1);
    s.hs = (s.hs - 2) & 0x1FF;
    compare("two frames run without drawing still scroll, every pixel", &s);

    /* reset: the program starts again */
    core->reset();
    frames(0, 10);
    s = (scene_t){0, 0, {false, false, false}, false, -1, true, false};
    compare("after reset(): start picture again, every pixel", &s);
    frames(PAD_C | PAD_RIGHT, 2);
    frames(PAD_C, 1);
    s.alt[2] = true;
    s.hs = 2;
    compare("after reset() the pad still works, every pixel", &s);
    core->close();
}

static void test_battery(void)
{
    char err[200] = "", st[400] = "", sav[1024];
    path(sav, sizeof sav, "bat.srm");
    unlink(sav);

    bool ok = open_rom("bat.md", "bat.srm", err, sizeof err);
    report(ok, "open battery ROM", "%s", err);
    if (!ok) {
        return;
    }
    /* a new save RAM reads $FF, as on most emulators */
    scene_t s = {0, 0, {false, false, false}, false, 0xFF, true, false};
    frames(0, 10);
    core->status(st, sizeof st);
    report(strstr(st, "sram=1 ") && strstr(st, "sram_on=1 "), "status: save RAM from the header, mapped", "'%s'", st);
    compare("battery ROM, new save RAM ($FF): all eight counter bits, every pixel", &s);

    /* Genesis A (player B) three times; the first press is held 5 frames and counts once */
    for (int i = 0; i < 3; i++) {
        s.alt[0] = true;
        press(PAD_B, i == 0 ? 5 : 1);
    }
    s.alt[0] = false;
    frames(0, 2);
    s.counter = 2;                      /* $FF + 3 */
    compare("3 presses of Genesis A: counter 2, every pixel", &s);
    core->status(st, sizeof st);
    report(strstr(st, "sram_written=1"), "status: save RAM written", "'%s'", st);
    report(core->flush(), "flush writes the save", NULL);
    int b1 = -1;
    long size = file_size("bat.srm", &b1);
    /* the header says $200001-$203FFF: the file holds $200000-$203FFF, the counter at byte 1 */
    report(size == 0x4000 && b1 == 2, "save file is 16384 bytes with byte 1 == 2", "size %ld byte1 %d", size, b1);
    core->close();

    ok = open_rom("bat.md", "bat.srm", err, sizeof err);
    report(ok, "reopen battery ROM with the same save", "%s", err);
    if (!ok) {
        return;
    }
    frames(0, 10);
    compare("reopened: the counter still shows 2, every pixel", &s);
    press(PAD_B, 2);
    s.counter = 3;
    compare("one more press: counter 3, every pixel", &s);
    core->close();                      /* close() alone writes the save */
    b1 = -1;
    size = file_size("bat.srm", &b1);
    report(size == 0x4000 && b1 == 3, "close() flushed the save: byte 1 == 3", "size %ld byte1 %d", size, b1);

    ok = open_rom("bat.md", "bat.srm", err, sizeof err);
    report(ok, "third open", "%s", err);
    if (ok) {
        frames(0, 10);
        core->reset();                  /* a soft reset keeps the save RAM */
        frames(0, 10);
        compare("after reset() the counter still shows 3, every pixel", &s);
        report(core->flush(), "flush with nothing new written succeeds", NULL);
        core->close();
    }
}

static void test_pal(void)
{
    char err[200] = "", st[400] = "";
    bool ok = open_rom("pal.md", NULL, err, sizeof err);
    report(ok, "open PAL ROM", "%s", err);
    if (!ok) {
        return;
    }
    scene_t s = {0, 0, {false, false, false}, false, -1, true, true};
    frames(0, 10);
    core->status(st, sizeof st);
    report(strstr(st, "pal=1 "), "PAL: the program picked 240 lines on a PAL console", "'%s'", st);
    compare("PAL: 320 x 240 picture, every pixel", &s);
    float fps = core->fps();
    report(fps >= 49.6f && fps <= 49.8f, "PAL: fps 49.70", "%.4f", fps);
    int min_n = 1 << 30, max_n = 0, ym_min = 1 << 30, ym_max = 0;
    for (int i = 0; i < 50; i++) {
        step(0, true);
        const int16_t *snd;
        int n = core->audio(&snd);
        if (n < min_n) min_n = n;
        if (n > max_n) max_n = n;
        if (ym2612_index < ym_min) ym_min = ym2612_index;
        if (ym2612_index > ym_max) ym_max = ym2612_index;
    }
    report(ym_min >= 1060 && ym_max <= 1061, "PAL: 1060 YM2612 samples a frame (313 lines)", "%d..%d", ym_min, ym_max);
    report(min_n >= 642 && max_n <= 645, "PAL: about 32000/49.70 audio frames per run_frame", "%d..%d", min_n, max_n);
    frames(PAD_DOWN, 20);
    frames(0, 1);
    s.vs = -20 & 0xFF;
    compare("PAL: scrolled down 20, every pixel", &s);
    core->close();
}

/* The interleaved .smd layout of the battery ROM: the same game, header and picture. */
static void test_smd(void)
{
    char err[200] = "", st[400] = "", plain_crc[16] = "";
    char p[1024];
    path(p, sizeof p, "bat.md");
    FILE *f = fopen(p, "rb");
    static uint8_t rom[0x10000], smd[512 + 0x10000];
    size_t n = f ? fread(rom, 1, sizeof rom, f) : 0;
    if (f) fclose(f);
    report(n == sizeof rom, "read the battery ROM for the .smd test", "%zu bytes", n);
    if (n != sizeof rom) {
        return;
    }
    if (open_rom("bat.md", NULL, err, sizeof err)) {
        core->status(st, sizeof st);
        const char *c = strstr(st, "crc=");
        if (c) snprintf(plain_crc, sizeof plain_crc, "%.12s", c);
        core->close();
    }
    memset(smd, 0, 512);
    smd[0] = sizeof rom / 0x4000;
    smd[1] = 0x03;
    smd[8] = 0xAA;
    smd[9] = 0xBB;
    for (size_t i = 0; i < sizeof rom; i += 0x4000) {
        for (size_t j = 0; j < 0x2000; j++) {
            smd[512 + i + j] = rom[i + 2 * j + 1];              /* odd bytes first */
            smd[512 + i + 0x2000 + j] = rom[i + 2 * j];         /* then the even ones */
        }
    }
    write_file("bat.smd", smd, sizeof smd);
    bool ok = open_rom("bat.smd", NULL, err, sizeof err);
    report(ok, "open the .smd copy", "%s", err);
    if (!ok) {
        return;
    }
    core->status(st, sizeof st);
    report(plain_crc[0] && strstr(st, plain_crc), ".smd: same ROM as the plain file (CRC)", "'%s' vs '%s'", st,
           plain_crc);
    report(strstr(st, "sram=1 ") != NULL, ".smd: save RAM header read", "'%s'", st);
    frames(0, 10);
    scene_t s = {0, 0, {false, false, false}, false, 0xFF, true, false};
    compare(".smd: every pixel (new save RAM: all eight counter bits)", &s);
    core->close();
}

static void test_refusals(void)
{
    char err[200];
    uint8_t junk[100];
    memset(junk, 0x55, sizeof junk);
    write_file("small.md", junk, sizeof junk);
    err[0] = 0;
    bool ok = open_rom("small.md", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a Genesis game"), "a 100-byte file is refused with 'Not a Genesis game'", "ok=%d '%s'",
           ok, err);

    static uint8_t big[0x1000];
    memset(big, 0x4E, sizeof big);
    write_file("nosega.md", big, sizeof big);
    err[0] = 0;
    ok = open_rom("nosega.md", NULL, err, sizeof err);
    report(!ok && strstr(err, "no cartridge header"), "a file without the header at $100 is refused", "ok=%d '%s'", ok, err);

    char p[1024];
    path(p, sizeof p, "huge.md");
    FILE *f = fopen(p, "wb");
    if (f) {
        fseek(f, 5 * 1024 * 1024 - 1, SEEK_SET);
        fputc(0, f);
        fclose(f);
    }
    err[0] = 0;
    ok = open_rom("huge.md", NULL, err, sizeof err);
    report(!ok && strstr(err, "over 4 MB"), "a 5 MB file is refused with 'over 4 MB'", "ok=%d '%s'", ok, err);

    err[0] = 0;
    ok = open_rom("nonexistent.md", NULL, err, sizeof err);
    report(!ok && strstr(err, "cannot be read"), "a missing file is refused with 'cannot be read'", "ok=%d '%s'", ok,
           err);

    for (int i = 0; i < 3; i++) {
        ok = open_rom("plain.md", NULL, err, sizeof err);
        if (!ok) {
            report(false, "open after refusals", "%s", err);
            return;
        }
        frames(0, 10);
        scene_t s = {0, 0, {false, false, false}, false, -1, true, false};
        char label[80];
        snprintf(label, sizeof label, "open #%d after refusals: every pixel", i + 1);
        compare(label, &s);
        core->close();
    }
    core->close();
    report(true, "close() twice does not crash", NULL);
}

int main(int argc, char **argv)
{
    bool verbose = false;
    const char *root = NULL, *work = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) verbose = true;
        else if (!root) root = argv[i];
        else work = argv[i];
    }
    if (!root) {
        fprintf(stderr, "usage: test_md REPO_ROOT [WORKDIR] [-v]\n");
        return 2;
    }
    setenv("RETRO_ROOT", root, 1);

    out = fdopen(dup(1), "w");
    setvbuf(out, NULL, _IOLBF, 0);
    if (!verbose) {
        if (!freopen("/dev/null", "w", stdout)) {       /* gwenesis logs with printf */
            return 2;
        }
    }
    if (work) {
        snprintf(dir, sizeof dir, "%s", work);
    } else {
        snprintf(dir, sizeof dir, "/tmp/test_md.XXXXXX");
        if (!mkdtemp(dir)) {
            perror("mkdtemp");
            return 2;
        }
    }
    if (!make_rom("plain.md", "") || !make_rom("bat.md", "--battery") || !make_rom("pal.md", "--pal")) {
        report(false, "build the test ROMs", NULL);
        return 1;
    }
    test_model();
    test_plain();
    test_battery();
    test_pal();
    test_smd();
    test_refusals();

    fprintf(out, "%d passed, %d failed\n", n_pass, n_fail);
    return n_fail ? 1 : 0;
}
