/*
 * Retro Plus: host test of the NES core against the generated test ROM.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Builds the ROMs with tools/testdata/nes_testrom.py (the picture is described at the top of that
 * file), runs main/core_nes.c through the plus_core interface and compares every pixel of the
 * frame with the picture computed here from that description and the PVM palette.
 *
 *   test_nes REPO_ROOT [WORKDIR] [-v]       -v: keep nofrendo's log on stdout
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nofrendo.h"
#include "plus_core.h"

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

#define CHECK(cond, name) report((cond), (name), NULL)

/* ---- the picture, as documented in tools/testdata/nes_testrom.py ---- */

#define BACKDROP 0x21
static const uint8_t bg_pal[4][3] = {{0x16, 0x2A, 0x12}, {0x28, 0x15, 0x31}, {0x06, 0x1A, 0x38}, {0x30, 0x25, 0x0B}};
static const uint8_t spr_pal[3] = {0x24, 0x27, 0x1C};
static const uint8_t alt_pal[4] = {0x0F, 0x3C, 0x04, 0x17};     /* backdrop, background 0 colours 1..3 */

typedef struct { int x, line, tile, attr; } spr_t;
static const spr_t sprites[8] = {
    {4, 32, 1, 0x00}, {40, 48, 2, 0x00}, {64, 64, 3, 0x00}, {88, 80, 4, 0x00},
    {112, 96, 4, 0x40}, {136, 112, 4, 0x80}, {160, 128, 4, 0xC0}, {184, 144, 3, 0x20},
};

typedef struct {
    int sx, sy;         /* scroll */
    bool alt;           /* A held: alternate palette 0 */
    int counter;        /* battery ROM: the byte at $6000, -1 for a ROM without the counter */
} scene_t;

static uint16_t *pal565;

/* colour index 0..3 of tile `tile` at (px, py) of the tile, as a sprite or a background tile */
static int tile_pixel(int tile, int px, int py)
{
    return tile < 4 ? tile : (px & 1) | ((py & 1) << 1);
}

/* the RGB565 of pixel x of frame row f */
static uint16_t expected(const scene_t *s, int x, int f)
{
    int line = f + 8;                                   /* NTSC hides 8 lines at the top */
    int X = (x + s->sx) & 255;
    int Y = (line + s->sy) % 240;
    int r = Y / 8, c = X / 8;
    int idx = (r + c) & 3;
    int p = (r >> 1) & 3;
    int bg;
    if (idx == 0) {
        bg = s->alt ? alt_pal[0] : BACKDROP;
    } else if (s->alt && p == 0) {
        bg = alt_pal[idx];
    } else {
        bg = bg_pal[p][idx - 1];
    }

    for (int i = 0; i < 16; i++) {
        spr_t sp;
        if (i < 8) {
            sp = sprites[i];
        } else {
            if (s->counter < 0 || !((s->counter >> (7 - (i - 8))) & 1)) {
                continue;
            }
            sp = (spr_t){16 + 16 * (i - 8), 208, 3, 0x00};
        }
        int px = x - sp.x, py = line - sp.line;
        if (px < 0 || px > 7 || py < 0 || py > 7) {
            continue;
        }
        if (sp.attr & 0x40) px = 7 - px;
        if (sp.attr & 0x80) py = 7 - py;
        int t = tile_pixel(sp.tile, px, py);
        if (t == 0) {
            continue;
        }
        if ((sp.attr & 0x20) && idx != 0) {
            break;                                      /* behind an opaque background pixel */
        }
        return pal565[spr_pal[t - 1]];
    }
    return pal565[bg];
}

static int distinct_colours(const scene_t *s)
{
    uint16_t seen[64];
    int n = 0;
    for (int f = 0; f < 224; f++) {
        for (int x = 0; x < 256; x++) {
            uint16_t v = expected(s, x, f);
            int k = 0;
            while (k < n && seen[k] != v) k++;
            if (k == n && n < 64) seen[n++] = v;
        }
    }
    return n;
}

/* ---- helpers ---- */

static const plus_core_t *core = &core_nes;
static char dir[512];

static void frames(uint32_t pad, int n)
{
    while (n-- > 0) {
        core->run_frame(pad, true);
    }
}

static bool compare(const char *name, const scene_t *s)
{
    const plus_frame_t *fr = core->frame();
    if (!fr || fr->w != 256 || fr->h != 224) {
        report(false, name, "frame is %dx%d, expected 256x224", fr ? fr->w : 0, fr ? fr->h : 0);
        return false;
    }
    int bad = 0, shown = 0;
    char first[200] = "";
    for (int f = 0; f < fr->h; f++) {
        for (int x = 0; x < fr->w; x++) {
            uint16_t got = fr->pixels[f * fr->stride + x], want = expected(s, x, f);
            if (got != want) {
                if (shown < 4) {
                    size_t l = strlen(first);
                    snprintf(first + l, sizeof first - l, " (x=%d,row=%d: %04X want %04X)", x, f, got, want);
                    shown++;
                }
                bad++;
            }
        }
    }
    report(bad == 0, name, "%d of %d pixels differ, first:%s", bad, fr->w * fr->h, first);
    return bad == 0;
}

static bool make_rom(const char *file, bool battery)
{
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "python3 -I '%s/tools/testdata/nes_testrom.py' -o '%s/%s'%s", getenv("RETRO_ROOT"), dir,
             file, battery ? " --battery" : "");
    return system(cmd) == 0;
}

static void path(char *buf, size_t len, const char *file)
{
    snprintf(buf, len, "%s/%s", dir, file);
}

static bool open_rom(const char *file, const char *save, char *err, size_t errlen)
{
    char p[600], sp[600];
    path(p, sizeof p, file);
    if (save) {
        path(sp, sizeof sp, save);
    }
    return core->open(p, save ? sp : NULL, err, errlen);
}

static long file_size(const char *file, int *byte0)
{
    char p[600];
    path(p, sizeof p, file);
    FILE *f = fopen(p, "rb");
    if (!f) {
        return -1;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    int b = fgetc(f);
    if (byte0) *byte0 = b;
    fclose(f);
    return n;
}

static void write_file(const char *file, const void *data, size_t len)
{
    char p[600];
    path(p, sizeof p, file);
    FILE *f = fopen(p, "wb");
    if (f) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

/* ---- the tests ---- */

static void test_model(void)
{
    scene_t s = {0, 0, false, -1};
    report(distinct_colours(&s) == 16, "picture uses 16 distinct colours (PVM palette)", "%d", distinct_colours(&s));
    s.alt = true;
    report(distinct_colours(&s) == 16, "alternate picture uses 16 distinct colours", "%d", distinct_colours(&s));
}

static void test_plain(void)
{
    char err[200] = "";
    char st[200] = "";
    bool ok = open_rom("plain.nes", "plain.sav", err, sizeof err);
    report(ok, "open plain ROM", "%s", err);
    if (!ok) {
        return;
    }
    core->status(st, sizeof st);
    report(strstr(st, "mapper=0 ") && strstr(st, "battery=0") && strstr(st, "pal=0"), "status: mapper=0 battery=0",
           "'%s'", st);

    scene_t s = {0, 0, false, -1};
    frames(0, 10);
    compare("start picture: every pixel (background, palettes, 8 sprites)", &s);
    report(core->frame()->stride == 256, "frame stride is 256", "%d", core->frame()->stride);

    /* A held: palette 0 and the backdrop change; the NMI of one frame shows in the next */
    s.alt = true;
    frames(PAD_A, 4);
    compare("A held: alternate palette, every pixel", &s);
    s.alt = false;
    frames(0, 3);
    compare("A released: normal palette again, every pixel", &s);

    /* Scroll: a frame of scroll_x += 1 for each frame RIGHT is held, scroll_y for DOWN */
    frames(PAD_RIGHT, 37);
    frames(PAD_DOWN, 45);
    frames(0, 1);
    s.sx = 37;
    s.sy = 45;
    compare("scroll right 37, down 45: every pixel", &s);
    frames(PAD_LEFT | PAD_UP | PAD_B | PAD_SELECT, 3);   /* these do nothing */
    compare("left, up, B, Select leave the scroll alone", &s);
    frames(PAD_RIGHT | PAD_DOWN | PAD_A, 220);      /* A as well: the palette follows one frame later */
    frames(0, 2);
    s.sx = (37 + 220) & 255;
    s.sy = (45 + 220) % 240;
    s.alt = false;
    compare("scroll wraps (x past 256, y past 240): every pixel", &s);

    /* sound and timing */
    int min_n = 1 << 30, max_n = 0, nonzero = 0;
    int16_t lo = 32767, hi = -32768;
    long total = 0;
    for (int i = 0; i < 60; i++) {
        core->run_frame(0, true);
        const int16_t *snd = NULL;
        int n = core->audio(&snd);
        if (n < min_n) min_n = n;
        if (n > max_n) max_n = n;
        total += n;
        for (int k = 0; k < n * 2; k++) {
            if (snd[k]) nonzero++;
            if (snd[k] < lo) lo = snd[k];
            if (snd[k] > hi) hi = snd[k];
        }
    }
    report(min_n >= 531 && max_n <= 535, "audio: about 32000/60 frames per run_frame", "%d..%d", min_n, max_n);
    report(total >= 31900 && total <= 32100, "audio: about 32000 frames in 60 run_frames", "%ld", total);
    report(nonzero > 0 && lo < hi, "audio: not silent, the square wave swings", "%d nonzero, %d..%d", nonzero, lo, hi);
    float fps = core->fps();
    report(fps >= 60.0f && fps <= 60.2f, "fps between 60.0 and 60.2", "%.4f", fps);

    /* reset: the program starts again, scroll and palette back at the start */
    core->reset();
    frames(0, 10);
    s = (scene_t){0, 0, false, -1};
    compare("after reset(): start picture again, every pixel", &s);
    report(core->flush(), "flush on a ROM without battery succeeds", NULL);
    report(file_size("plain.sav", NULL) < 0, "no save file written for a ROM without battery", NULL);

    core->close();
}

static void test_battery(void)
{
    char err[200] = "";
    char st[200] = "";
    char sav[600];
    path(sav, sizeof sav, "bat.sav");
    unlink(sav);

    bool ok = open_rom("bat.nes", "bat.sav", err, sizeof err);
    report(ok, "open battery ROM", "%s", err);
    if (!ok) {
        return;
    }
    core->status(st, sizeof st);
    report(strstr(st, "mapper=0 ") && strstr(st, "battery=1"), "status: mapper=0 battery=1", "'%s'", st);
    scene_t s = {0, 0, false, 0};
    frames(0, 10);
    compare("battery ROM, counter 0: every pixel", &s);

    /* Start pressed three times; the first press is held for 5 frames and still counts once */
    for (int i = 0; i < 3; i++) {
        frames(PAD_START, i == 0 ? 5 : 1);
        frames(0, 3);
    }
    frames(0, 2);
    s.counter = 3;
    compare("battery ROM after 3 Start presses: counter bits shown, every pixel", &s);
    report(core->flush(), "flush writes the save", NULL);
    int b0 = -1;
    long size = file_size("bat.sav", &b0);
    report(size == 8192 && b0 == 3, "save file is 8192 bytes with byte 0 == 3", "size %ld byte0 %d", size, b0);
    core->close();

    ok = open_rom("bat.nes", "bat.sav", err, sizeof err);
    report(ok, "reopen battery ROM with the same save path", "%s", err);
    if (!ok) {
        return;
    }
    frames(0, 10);
    compare("reopened: the counter still shows 3, every pixel", &s);
    frames(PAD_START, 2);
    frames(0, 3);
    s.counter = 4;
    compare("one more press: counter 4, every pixel", &s);

    /* close() alone must write the save */
    core->close();
    b0 = -1;
    size = file_size("bat.sav", &b0);
    report(size == 8192 && b0 == 4, "close() flushed the save: byte 0 == 4", "size %ld byte0 %d", size, b0);

    ok = open_rom("bat.nes", "bat.sav", err, sizeof err);
    report(ok, "third open", "%s", err);
    if (ok) {
        frames(0, 10);
        compare("third open: counter 4, every pixel", &s);
        core->reset();                  /* a soft reset keeps the battery RAM */
        frames(0, 10);
        compare("after reset() the counter still shows 4, every pixel", &s);
        frames(PAD_START, 2);
        frames(0, 3);
        s.counter = 5;
        compare("and the next Start press makes it 5, every pixel", &s);
        core->close();
    }
}

static void test_refusals(void)
{
    char err[200];

    uint8_t junk[4096];
    uint32_t x = 12345;
    for (size_t i = 0; i < sizeof junk; i++) {
        x = x * 1664525u + 1013904223u;
        junk[i] = (uint8_t)(x >> 24);
    }
    junk[0] = 'X';                      /* not an iNES, FDS or NSF magic */
    write_file("junk.nes", junk, sizeof junk);
    err[0] = 0;
    bool ok = open_rom("junk.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a NES game"), "random bytes are refused with 'Not a NES game'", "ok=%d '%s'", ok,
           err);

    write_file("empty.nes", "", 0);
    err[0] = 0;
    ok = open_rom("empty.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a NES game"), "an empty file is refused with 'Not a NES game'", "ok=%d '%s'", ok,
           err);

    /* mapper 8 is not in nofrendo's table (components/nofrendo/mappers/mappers.h) */
    char p[600];
    path(p, sizeof p, "plain.nes");
    FILE *f = fopen(p, "rb");
    static uint8_t rom[40976];
    size_t n = f ? fread(rom, 1, sizeof rom, f) : 0;
    if (f) fclose(f);
    report(n == sizeof rom, "read the generated ROM back", "%zu bytes", n);
    rom[6] = (uint8_t)((rom[6] & 0x0F) | 0x80);
    rom[7] = 0;
    write_file("map8.nes", rom, sizeof rom);
    err[0] = 0;
    ok = open_rom("map8.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "mapper"), "unsupported mapper 8 is refused with the mapper message", "ok=%d '%s'", ok,
           err);

    /* a header that promises more than the file holds is refused (C9 review, 2026-12-07): with the
       trainer flag and a file under 0x210 bytes the checksum used to run over about 4 GB; without
       the flag the mappers read past the end of the file's buffer */
    rom[6] = 0x00;                      /* mapper 0 again, no trainer */
    rom[7] = 0;
    write_file("short.nes", rom, sizeof rom - 1);
    err[0] = 0;
    ok = open_rom("short.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a NES game"), "a ROM one byte short of its header's size is refused",
           "ok=%d '%s'", ok, err);

    write_file("cut.nes", rom, 1024);
    err[0] = 0;
    ok = open_rom("cut.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a NES game"), "a ROM cut to 1 KB is refused", "ok=%d '%s'", ok, err);

    rom[6] |= 0x04;                     /* trainer flag */
    write_file("trainer_short.nes", rom, 0x100);
    err[0] = 0;
    ok = open_rom("trainer_short.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a NES game"), "trainer flag and a file under 0x210 bytes is refused",
           "ok=%d '%s'", ok, err);

    write_file("trainer_16.nes", rom, 16);
    err[0] = 0;
    ok = open_rom("trainer_16.nes", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a NES game"), "trainer flag and a header-only file is refused", "ok=%d '%s'", ok,
           err);

    /* the core is usable again after refusals, and open/close repeats */
    for (int i = 0; i < 3; i++) {
        ok = open_rom("plain.nes", NULL, err, sizeof err);
        if (!ok) {
            report(false, "open after refusals", "%s", err);
            return;
        }
        frames(0, 10);
        scene_t s = {0, 0, false, -1};
        char name[80];
        snprintf(name, sizeof name, "open #%d after refusals: every pixel", i + 1);
        compare(name, &s);
        core->close();
    }
    core->close();                      /* closing twice is harmless */
    CHECK(true, "close() twice does not crash");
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
        fprintf(stderr, "usage: test_nes REPO_ROOT [WORKDIR] [-v]\n");
        return 2;
    }
    setenv("RETRO_ROOT", root, 1);

    out = fdopen(dup(1), "w");
    setvbuf(out, NULL, _IOLBF, 0);
    if (!verbose) {
        if (!freopen("/dev/null", "w", stdout)) {       /* nofrendo logs with printf */
            return 2;
        }
    }

    if (work) {
        snprintf(dir, sizeof dir, "%s", work);
    } else {
        snprintf(dir, sizeof dir, "/tmp/test_nes.XXXXXX");
        if (!mkdtemp(dir)) {
            perror("mkdtemp");
            return 2;
        }
    }

    pal565 = nofrendo_buildpalette(NES_PALETTE_PVM, 16);
    if (!pal565 || !make_rom("plain.nes", false) || !make_rom("bat.nes", true)) {
        fprintf(out, "FAIL: could not build the test ROMs or the palette\n");
        return 1;
    }

    test_model();
    test_plain();
    test_battery();
    test_refusals();

    free(pal565);
    fprintf(out, "%d passed, %d failed\n", n_pass, n_fail);
    return n_fail ? 1 : 0;
}
