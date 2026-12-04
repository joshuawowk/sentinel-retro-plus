/*
 * Retro Plus: host test of the Master System and Game Gear core against the generated test ROM.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Builds the ROMs with tools/testdata/sms_testrom.py (the picture is described at the top of that
 * file), runs main/core_sms.c through the plus_core interface (core_sms with .sms files, core_gg
 * with .gg files) and compares every pixel of the frame with the picture computed here from that
 * description and smsplus's colour conversion (render.c: palette_sync, MAKE_PIXEL).
 *
 *   test_sms REPO_ROOT [WORKDIR] [-v]       -v: keep smsplus's log on stdout
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

/* ---- the picture, as documented in tools/testdata/sms_testrom.py ---- */

/* CRAM entries 0..31 as (r, g, b), 0..3 per channel */
static const uint8_t cram[32][3] = {
    {0, 0, 0}, {3, 0, 0}, {0, 3, 0}, {0, 0, 3}, {3, 3, 0}, {3, 3, 3}, {2, 2, 2}, {3, 0, 3},
    {0, 3, 3}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1},
    {0, 0, 1}, {2, 0, 0}, {0, 2, 0}, {0, 0, 2}, {2, 2, 0}, {3, 3, 3}, {3, 1, 0}, {1, 3, 0},
    {0, 1, 3}, {3, 2, 2}, {2, 3, 2}, {2, 2, 3}, {3, 3, 1}, {1, 1, 2}, {2, 1, 1}, {3, 0, 2},
};
static const uint8_t alt_cram[4][3] = {{1, 2, 3}, {3, 2, 1}, {2, 2, 2}, {2, 3, 3}};   /* entries 1..4, button 2 */

typedef struct { int x, top, tile; } spr_t;
static const spr_t sprites[8] = {
    {56, 32, 7}, {80, 48, 8}, {104, 64, 9}, {128, 80, 4}, {152, 96, 4}, {156, 100, 7}, {176, 112, 8}, {188, 132, 9},
};

typedef struct {
    int sx, sy;         /* scroll registers 8 and 9 */
    bool alt;           /* button 2 held: alternate colours */
    bool flag;          /* Pause / Start toggle: marker sprite and backdrop */
    int counter;        /* battery ROM: the byte at $8000, -1 for a ROM without the counter */
} scene_t;

static bool gg;         /* the console being tested */

/* colour index 0..15 of tile `tile` at (px, py) of the tile */
static int tile_index(int tile, int px, int py)
{
    switch (tile) {
    case 4: return 5 + ((px & 1) | ((py & 1) << 1));
    case 5: return 0;
    case 6: return ((px ^ py) & 1) ? 3 : 0;
    case 7: case 8: case 9: case 10: return tile + 2;
    default: return tile + 1;
    }
}

/* The colour shown at picture pixel (x, y): a CRAM entry 0..31, or 32 + k for the alternate
 * colour k of entries 1..4 */
static int entry_at(const scene_t *s, int x, int y)
{
    int X = (x - s->sx) & 255;                          /* reg 8 moves the picture right */
    int Y = (y + s->sy) % 224;                          /* 28 name table rows */
    int r = Y / 8, c = X / 8;
    int tile = (r + c) & 3, pal = (r >> 1) & 1, prio = 0;
    if ((r == 16 || r == 17) && (c == 23 || c == 24)) {
        tile = 6;
        pal = 0;
        prio = 1;
    }
    int bg = tile_index(tile, X & 7, Y & 7);
    int ent = bg + 16 * pal;

    for (int i = 0; i < 17; i++) {
        int sx, top, t;
        if (i < 8) {
            sx = sprites[i].x;
            top = sprites[i].top;
            t = sprites[i].tile;
        } else if (i < 16) {
            sx = 56 + 16 * (i - 8);
            top = 152;
            t = s->counter >= 0 && ((s->counter >> (7 - (i - 8))) & 1) ? 7 : 5;
        } else {
            sx = 192;
            top = 40;
            t = s->flag ? 10 : 5;
        }
        int px = x - sx, py = y - top;
        if (px < 0 || px > 7 || py < 0 || py > 7) {
            continue;
        }
        int idx = tile_index(t, px, py);
        if (idx == 0) {
            continue;
        }
        if (!(prio && bg != 0)) {
            ent = 16 + idx;                             /* the lowest sprite number wins */
        }
        break;
    }
    if (x < 8) {
        ent = 16 + (s->flag ? 15 : 0);                  /* left column blanked (SMS; outside the GG window) */
    }
    if (s->alt && ent >= 1 && ent <= 4) {
        ent += 31;
    }
    return ent;
}

/* smsplus's conversion (render.c palette_sync + MAKE_PIXEL): SMS 2-bit channels expand to
 * 0, 44, 124, 220; GG 4-bit channels to (v << 4) | v; then 5-6-5 by truncation */
static uint16_t rgb565(int entry)
{
    static const int sms_expand[4] = {0, (5 << 3) + (1 << 2), (15 << 3) + (1 << 2), (27 << 3) + (1 << 2)};
    const uint8_t *c = entry >= 32 ? alt_cram[entry - 32] : cram[entry];
    int v[3];
    for (int i = 0; i < 3; i++) {
        v[i] = gg ? ((c[i] * 5) << 4) | (c[i] * 5) : sms_expand[c[i]];
    }
    return (uint16_t)(((v[0] << 8) & 0xF800) | ((v[1] << 3) & 0x07E0) | ((v[2] >> 3) & 0x001F));
}

/* the expected RGB565 of pixel (fx, fy) of the frame */
static uint16_t expected(const scene_t *s, int fx, int fy)
{
    return rgb565(entry_at(s, fx + (gg ? 48 : 0), fy + (gg ? 24 : 0)));
}

/* every CRAM entry the picture shows must have its own colour, or a wrong entry could pass */
static void model_distinct(const char *name, const scene_t *s)
{
    uint16_t seen[40];
    int ent[40], n = 0, clash = 0;
    int w = gg ? 160 : 256, h = gg ? 144 : 192;
    for (int fy = 0; fy < h; fy++) {
        for (int fx = 0; fx < w; fx++) {
            int e = entry_at(s, fx + (gg ? 48 : 0), fy + (gg ? 24 : 0));
            int k = 0;
            while (k < n && ent[k] != e) k++;
            if (k == n) {
                ent[n] = e;
                seen[n++] = rgb565(e);
            }
        }
    }
    for (int a = 0; a < n; a++) {
        for (int b = a + 1; b < n; b++) {
            if (seen[a] == seen[b]) clash++;
        }
    }
    report(clash == 0 && n >= 16, name, "%d entries, %d share a colour", n, clash);
}

/* ---- helpers ---- */

static const plus_core_t *core;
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
    int w = gg ? 160 : 256, h = gg ? 144 : 192;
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

static const char *ext(void)
{
    return gg ? "gg" : "sms";
}

static bool make_rom(const char *base, bool battery)
{
    char cmd[2200];
    snprintf(cmd, sizeof cmd, "python3 -I '%s/tools/testdata/sms_testrom.py' -o '%s/%s.%s'%s%s", getenv("RETRO_ROOT"),
             dir, base, ext(), gg ? " --gg" : "", battery ? " --battery" : "");
    return system(cmd) == 0;
}

static void path(char *buf, size_t len, const char *file)
{
    snprintf(buf, len, "%s/%s", dir, file);
}

/* base: "plain" -> plain.sms or plain.gg; save: file name or NULL */
static bool open_rom(const char *base, const char *save, char *err, size_t errlen)
{
    char name[100], p[1024], sp[1024];
    snprintf(name, sizeof name, "%s.%s", base, ext());
    path(p, sizeof p, name);
    if (save) {
        path(sp, sizeof sp, save);
    }
    return core->open(p, save ? sp : NULL, err, errlen);
}

static long file_size(const char *file, int *byte0)
{
    char p[1024];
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
    char p[1024];
    path(p, sizeof p, file);
    FILE *f = fopen(p, "wb");
    if (f) {
        fwrite(data, 1, len, f);
        fclose(f);
    }
}

/* "<name> (SMS)" / "<name> (GG)" */
static const char *tag(const char *name)
{
    static char buf[300];
    snprintf(buf, sizeof buf, "%s: %s", gg ? "GG" : "SMS", name);
    return buf;
}

static void press(uint32_t pad, int held)
{
    frames(pad, held);
    frames(0, 3);
}

/* ---- the tests ---- */

static void test_model(void)
{
    scene_t s = {0, 0, false, false, 255};
    model_distinct(tag("model: normal picture, all counter bits: each CRAM entry shown has its own colour"), &s);
    s.alt = true;
    model_distinct(tag("model: alternate colours: each CRAM entry shown has its own colour"), &s);
    s.alt = false;
    s.flag = true;
    s.sx = 5;
    s.sy = 100;
    model_distinct(tag("model: toggle on, scrolled: each CRAM entry shown has its own colour"), &s);
}

static void test_plain(void)
{
    char err[200] = "";
    char st[300] = "";
    bool ok = open_rom("plain", "plain.sav", err, sizeof err);
    report(ok, tag("open plain ROM"), "%s", err);
    if (!ok) {
        return;
    }
    core->status(st, sizeof st);
    if (gg) {
        report(strstr(st, "console=0x40 ") && strstr(st, "pal=0"), tag("status: Game Gear (0x40), NTSC"), "'%s'", st);
    } else {
        report((strstr(st, "console=0x20 ") || strstr(st, "console=0x21 ")) && strstr(st, "pal=0"),
               tag("status: Master System (0x20/0x21), NTSC"), "'%s'", st);
    }
    report(strstr(st, "sram=0"), tag("status: no cartridge RAM mapped by the plain ROM"), "'%s'", st);

    scene_t s = {0, 0, false, false, -1};
    frames(0, 10);
    compare(tag("start picture: every pixel (background, palettes, 8 sprites, priority, left column)"), &s);
    report(core->frame()->stride == 256, tag("frame stride is 256"), "%d", core->frame()->stride);

    /* button 2 (PAD_A) held: entries 1..4 change; the interrupt of one frame shows in the next */
    s.alt = true;
    frames(PAD_A, 4);
    compare(tag("button 2 held: alternate colours, every pixel"), &s);
    s.alt = false;
    frames(0, 3);
    compare(tag("button 2 released: normal colours again, every pixel"), &s);

    /* scroll: reg 8 + 1 per frame of RIGHT, reg 9 + 1 per frame of DOWN */
    frames(PAD_RIGHT, 37);
    frames(PAD_DOWN, 45);
    frames(0, 1);
    s.sx = 37;
    s.sy = 45;
    compare(tag("scroll right 37, down 45: every pixel"), &s);
    frames(PAD_LEFT, 10);
    frames(PAD_UP, 5);
    frames(0, 1);
    s.sx = 27;
    s.sy = 40;
    compare(tag("left 10, up 5: every pixel"), &s);
    frames(PAD_B | PAD_SELECT, 3);                      /* button 1 does nothing without the counter, Select nothing */
    compare(tag("button 1 and Select leave the picture alone"), &s);
    frames(PAD_RIGHT | PAD_DOWN | PAD_A, 230);          /* reg 8 wraps at 256, reg 9 at 224 */
    frames(0, 2);
    s.sx = (27 + 230) & 255;
    s.sy = (40 + 230) % 224;
    compare(tag("scroll wraps (x past 256, y past 224): every pixel"), &s);
    frames(PAD_UP, 60);                                 /* 46 - 60: from 0 down to 223 */
    frames(PAD_LEFT, 5);
    frames(0, 1);
    s.sy = (s.sy + 224 - 60) % 224;
    s.sx = (s.sx + 256 - 5) & 255;
    compare(tag("up past 0 wraps to 223, left past 0 to 255: every pixel"), &s);

    /* Pause (SMS, once per press) / Start (GG, per press edge): marker sprite and backdrop */
    s.flag = true;
    frames(PAD_START, 5);
    frames(0, 2);
    compare(tag("Start (Pause on the SMS) held 5 frames toggles once: marker and backdrop, every pixel"), &s);
    s.flag = false;
    press(PAD_START, 1);
    compare(tag("second press toggles back, every pixel"), &s);
    s.flag = true;
    press(PAD_START | PAD_A | PAD_RIGHT, 2);
    s.sx = (s.sx + 2) & 255;
    compare(tag("third press (with button 2 and right held): toggle on, every pixel"), &s);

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
    report(min_n >= 533 && max_n <= 535, tag("audio: about 32000/59.92 frames per run_frame"), "%d..%d", min_n, max_n);
    report(total >= 31900 && total <= 32150, tag("audio: about 32000 frames in 60 run_frames"), "%ld", total);
    report(nonzero > 0 && lo < hi && lo < -500 && hi > 500, tag("audio: not silent, the tone swings"),
           "%d nonzero, %d..%d", nonzero, lo, hi);
    float fps = core->fps();
    report(fps >= 59.8f && fps <= 60.0f, tag("fps 59.9 +/- 0.1"), "%.4f", fps);

    /* reset: the program starts again, scroll, colours and toggle back at the start */
    core->reset();
    frames(0, 10);
    s = (scene_t){0, 0, false, false, -1};
    compare(tag("after reset(): start picture again, every pixel"), &s);
    frames(PAD_A | PAD_RIGHT, 2);
    frames(PAD_A, 1);                                   /* the registers of frame 2 show in frame 3 */
    s.alt = true;
    s.sx = 2;
    compare(tag("after reset() the pad still works, every pixel"), &s);
    report(core->flush(), tag("flush on a ROM without battery succeeds"), NULL);
    report(file_size("plain.sav", NULL) < 0, tag("no save file written for a ROM without battery"), NULL);

    core->close();
}

static void test_battery(void)
{
    char err[200] = "";
    char st[300] = "";
    char sav[1024];
    path(sav, sizeof sav, "bat.sav");
    unlink(sav);

    bool ok = open_rom("bat", "bat.sav", err, sizeof err);
    report(ok, tag("open battery ROM"), "%s", err);
    if (!ok) {
        return;
    }
    scene_t s = {0, 0, false, false, 0};
    frames(0, 10);
    core->status(st, sizeof st);
    report(strstr(st, "sram=1"), tag("status: cartridge RAM mapped by the program"), "'%s'", st);
    compare(tag("battery ROM, counter 0: every pixel"), &s);

    /* button 1 (PAD_B) pressed three times; the first press is held for 5 frames and still counts once */
    for (int i = 0; i < 3; i++) {
        press(PAD_B, i == 0 ? 5 : 1);
    }
    frames(0, 2);
    s.counter = 3;
    compare(tag("battery ROM after 3 presses of button 1: counter bits shown, every pixel"), &s);
    report(core->flush(), tag("flush writes the save"), NULL);
    int b0 = -1;
    long size = file_size("bat.sav", &b0);
    report(size == 32768 && b0 == 3, tag("save file is 32768 bytes with byte 0 == 3"), "size %ld byte0 %d", size, b0);
    core->close();

    ok = open_rom("bat", "bat.sav", err, sizeof err);
    report(ok, tag("reopen battery ROM with the same save path"), "%s", err);
    if (!ok) {
        return;
    }
    frames(0, 10);
    compare(tag("reopened: the counter still shows 3, every pixel"), &s);
    press(PAD_B, 2);
    s.counter = 4;
    compare(tag("one more press: counter 4, every pixel"), &s);

    /* close() alone must write the save */
    core->close();
    b0 = -1;
    size = file_size("bat.sav", &b0);
    report(size == 32768 && b0 == 4, tag("close() flushed the save: byte 0 == 4"), "size %ld byte0 %d", size, b0);

    ok = open_rom("bat", "bat.sav", err, sizeof err);
    report(ok, tag("third open"), "%s", err);
    if (ok) {
        frames(0, 10);
        compare(tag("third open: counter 4, every pixel"), &s);
        core->reset();                  /* a soft reset keeps the battery RAM */
        frames(0, 10);
        compare(tag("after reset() the counter still shows 4, every pixel"), &s);
        press(PAD_B, 2);
        s.counter = 5;
        compare(tag("and the next press makes it 5, every pixel"), &s);
        frames(PAD_B, 1);
        frames(0, 3);
        frames(PAD_B, 1);
        frames(0, 3);
        s.counter = 7;
        compare(tag("two more presses, 4 frames apart: 7, every pixel"), &s);
        core->close();
    }
}

static void test_refusals(void)
{
    char err[200];
    char name[100];

    uint8_t junk[100];
    memset(junk, 0x55, sizeof junk);
    snprintf(name, sizeof name, "small.%s", ext());
    write_file(name, junk, sizeof junk);
    err[0] = 0;
    bool ok = open_rom("small", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a Master System or Game Gear game"),
           tag("a 100-byte file is refused with 'Not a Master System or Game Gear game'"), "ok=%d '%s'", ok, err);

    snprintf(name, sizeof name, "empty.%s", ext());
    write_file(name, "", 0);
    err[0] = 0;
    ok = open_rom("empty", NULL, err, sizeof err);
    report(!ok && strstr(err, "Not a Master System or Game Gear game"),
           tag("an empty file is refused with the same message"), "ok=%d '%s'", ok, err);

    err[0] = 0;
    ok = open_rom("nonexistent", NULL, err, sizeof err);
    report(!ok && strstr(err, "cannot be read"), tag("a missing file is refused with 'cannot be read'"), "ok=%d '%s'",
           ok, err);

    /* the core is usable again after refusals, and open/close repeats */
    for (int i = 0; i < 3; i++) {
        ok = open_rom("plain", NULL, err, sizeof err);
        if (!ok) {
            report(false, tag("open after refusals"), "%s", err);
            return;
        }
        frames(0, 10);
        scene_t s = {0, 0, false, false, -1};
        char label[80];
        snprintf(label, sizeof label, "open #%d after refusals: every pixel", i + 1);
        compare(tag(label), &s);
        core->close();
    }
    core->close();                      /* closing twice is harmless */
    CHECK(true, tag("close() twice does not crash"));
}

/* a Master System ROM with the extension .gg is run as a Game Gear game */
static void test_gg_extension(void)
{
    char err[200] = "", st[300] = "", from[1024], to[1024];
    snprintf(from, sizeof from, "%s/plain.sms", dir);
    snprintf(to, sizeof to, "%s/forced.gg", dir);
    char cmd[2200];
    snprintf(cmd, sizeof cmd, "cp '%s' '%s'", from, to);
    if (system(cmd) != 0) {
        report(false, "GG extension: copy the ROM", NULL);
        return;
    }
    core = &core_gg;
    char p[1024];
    path(p, sizeof p, "forced.gg");
    bool ok = core->open(p, NULL, err, sizeof err);
    report(ok, "GG extension: open an SMS-header ROM as .gg", "%s", err);
    if (!ok) {
        return;
    }
    frames(0, 10);
    core->status(st, sizeof st);
    const plus_frame_t *fr = core->frame();
    report(strstr(st, "console=0x40 ") && fr->w == 160 && fr->h == 144, "GG extension: .gg file runs as a Game Gear (0x40, 160x144)",
           "'%s' %dx%d", st, fr->w, fr->h);
    core->close();
}

static int run_console(bool is_gg)
{
    gg = is_gg;
    core = gg ? &core_gg : &core_sms;
    int failed_before = n_fail;
    if (!make_rom("plain", false) || !make_rom("bat", true)) {
        report(false, tag("build the test ROMs"), NULL);
        return 1;
    }
    test_model();
    test_plain();
    test_battery();
    test_refusals();
    return n_fail > failed_before;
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
        fprintf(stderr, "usage: test_sms REPO_ROOT [WORKDIR] [-v]\n");
        return 2;
    }
    setenv("RETRO_ROOT", root, 1);

    out = fdopen(dup(1), "w");
    setvbuf(out, NULL, _IOLBF, 0);
    if (!verbose) {
        if (!freopen("/dev/null", "w", stdout)) {       /* smsplus logs with printf */
            return 2;
        }
    }

    if (work) {
        snprintf(dir, sizeof dir, "%s", work);
    } else {
        snprintf(dir, sizeof dir, "/tmp/test_sms.XXXXXX");
        if (!mkdtemp(dir)) {
            perror("mkdtemp");
            return 2;
        }
    }

    run_console(false);
    run_console(true);
    test_gg_extension();

    fprintf(out, "%d passed, %d failed\n", n_pass, n_fail);
    return n_fail ? 1 : 0;
}
