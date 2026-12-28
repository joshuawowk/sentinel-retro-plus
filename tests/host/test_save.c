/* SPDX-License-Identifier: GPL-2.0-or-later
 * A save that cannot be written leaves the old one; an interrupted replace is put right. */
#undef NDEBUG
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#include "plus_util.h"

static size_t load(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "rb");
    size_t got = f ? fread(buf, 1, n, f) : 0;
    if (f) {
        fclose(f);
    }
    return got;
}

int main(int argc, char **argv)
{
    assert(argc > 1 && chdir(argv[1]) == 0);
    static char big[8192], buf[8192];
    memset(big, 'n', sizeof(big));
    assert(plus_save_write("game.sav", "old", 3) && load("game.sav", buf, 3) == 3);

    signal(SIGXFSZ, SIG_IGN);       /* writes past the limit fail, as on a full or failing card */
    struct rlimit all, small;
    getrlimit(RLIMIT_FSIZE, &all);
    small = all;
    small.rlim_cur = 16;
    setrlimit(RLIMIT_FSIZE, &small);
    assert(!plus_save_write("game.sav", big, sizeof(big)));
    setrlimit(RLIMIT_FSIZE, &all);
    assert(load("game.sav", buf, sizeof(buf)) == 3 && !memcmp(buf, "old", 3));
    assert(access("game.sav.tmp", F_OK) != 0);

    assert(plus_save_write("game.sav", big, sizeof(big)));
    assert(load("game.sav", buf, sizeof(buf)) == sizeof(big) && load("game.sav.bak", buf, 4) == 3);
    assert(rename("game.sav", "game.sav.bak.x") == 0);   /* cut between the two renames */
    plus_save_recover("game.sav");                      /* no .tmp: deleted by the user, stays so */
    assert(access("game.sav", F_OK) != 0);
    FILE *f = fopen("game.sav.tmp", "wb");
    assert(f && fclose(f) == 0);
    plus_save_recover("game.sav");
    assert(load("game.sav", buf, sizeof(buf)) == 3 && !memcmp(buf, "old", 3));
    puts("save: ok");
    return 0;
}
