/* SPDX-License-Identifier: GPL-3.0-only */
/* FM1-CPC-Tracker's song tool for the computer: the firmware's own song, player and export code,
 * built for the host (host/build_tool.sh -> build/host/fm1cpc_tool).
 *
 *   fm1cpc_tool demo OUT.fm1c                    write the example song (NEON CPC)
 *   fm1cpc_tool info IN.fm1c                     title, size, length
 *   fm1cpc_tool ym IN.fm1c OUT.ym [options]      export to YM6 (for Arkos Tracker 3, ST-Sound, ...)
 *       --flat        frame after frame instead of register after register (AT3 writes the latter)
 *       --loops N     play the loop part N more times
 *   fm1cpc_tool dump IN.fm1c [N]                 the first N (default 20) frames' registers, as text
 *
 * IN.fm1c is a song as the FM-1 saves it (the "FM1C" stream: the link's song download). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "trk/player.h"
#include "trk/demo_song.h"
#include "trk/ym6.h"

song_t song;

static FILE *fin;
static int get_byte(void *ctx)
{
    (void)ctx;
    return fgetc(fin);
}
static void put_bytes(void *ctx, const uint8_t *b, uint32_t n)
{
    if (fwrite(b, 1, n, (FILE *)ctx) != n)
        perror("write");
}
static int file_sink(void *ctx, const uint8_t *d, uint32_t n)
{
    return fwrite(d, 1, n, (FILE *)ctx) == n ? 0 : 1;
}

static int load(const char *path)
{
    int r;
    fin = fopen(path, "rb");
    if (!fin) {
        perror(path);
        return 1;
    }
    r = song_read(&song, get_byte, NULL);
    fclose(fin);
    if (r) {
        fprintf(stderr, "%s: not a valid FM1C song (error %d)\n", path, r);
        return 1;
    }
    return 0;
}

static const char *err_name(int e)
{
    switch (e) {
    case YM6_E_ARG: return "bad argument";
    case YM6_E_SINK: return "write failed";
    case YM6_E_TOO_LONG: return "song too long";
    case YM6_E_REPLAY: return "replay differs";
    case YM6_E_CANCEL: return "cancelled";
    default: return "error";
    }
}

static void dump_hook(const uint8_t r[16])
{
    static int n;
    static int limit = 20;
    if (!r) {
        n = 0;
        return;
    }
    if (n < limit) {
        int k;
        printf("%5d:", n);
        for (k = 0; k < 14; k++)
            printf(" %02X", r[k]);
        printf("\n");
    }
    n++;
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "";
    if (!strcmp(cmd, "demo") && argc == 3) {
        FILE *f = fopen(argv[2], "wb");
        uint32_t n;
        if (!f) {
            perror(argv[2]);
            return 1;
        }
        demo_song(&song);
        n = song_write(&song, put_bytes, f);
        fclose(f);
        printf("%s: %u bytes\n", argv[2], (unsigned)n);
        return 0;
    }
    if (!strcmp(cmd, "info") && argc == 3) {
        ym6_info_t in;
        if (load(argv[2]))
            return 1;
        if (ym6_measure(NULL, &in)) {
            fprintf(stderr, "cannot play the song\n");
            return 1;
        }
        printf("title    %s\nauthor   %s\nclock    %s (%u Hz), replay %u Hz\npositions %u, rows %u, speed %u\n"
               "frames   %u (%u.%02u s), loop at frame %u\n",
               song.title, song.author, clock_name(song.clock), (unsigned)song_clock(&song), (unsigned)in.rate,
               song.nord, song.rows, song.speed, (unsigned)in.frames, (unsigned)(in.frames / in.rate),
               (unsigned)(in.frames % in.rate * 100 / in.rate), (unsigned)in.loop_frame);
        return 0;
    }
    if (!strcmp(cmd, "ym") && argc >= 4) {
        ym6_opts_t o;
        ym6_info_t in;
        FILE *f;
        int i, r;
        ym6_opts_default(&o);
        for (i = 4; i < argc; i++) {
            if (!strcmp(argv[i], "--flat"))
                o.interleaved = 0;
            else if (!strcmp(argv[i], "--loops") && i + 1 < argc)
                o.extra_loops = (uint16_t)atoi(argv[++i]);
            else {
                fprintf(stderr, "unknown option %s\n", argv[i]);
                return 2;
            }
        }
        if (load(argv[2]))
            return 1;
        f = fopen(argv[3], "wb");
        if (!f) {
            perror(argv[3]);
            return 1;
        }
        r = ym6_export(file_sink, f, &o, &in);
        fclose(f);
        if (r) {
            fprintf(stderr, "export failed: %s (%d)\n", err_name(r), r);
            remove(argv[3]);
            return 1;
        }
        printf("%s: YM6, %u frames, loop at %u, %u bytes\n", argv[3], (unsigned)in.frames, (unsigned)in.loop_frame,
               (unsigned)in.bytes);
        return 0;
    }
    if (!strcmp(cmd, "dump") && argc >= 3) {
        if (load(argv[2]))
            return 1;
        player_init(48000);
        player.frame_hook = dump_hook;
        player.stop_at_end = 1;
        dump_hook(NULL);
        player_post(PC_PLAY, 0, 0, 0);
        player_run_commands();
        {
            int n = argc > 3 ? atoi(argv[3]) : 20, k;
            for (k = 0; k < n && player.playing; k++)
                player_step();
        }
        return 0;
    }
    fprintf(stderr,
            "usage: fm1cpc_tool demo OUT.fm1c | info IN.fm1c | ym IN.fm1c OUT.ym [--flat] [--loops N] | dump IN.fm1c [N]\n");
    return 2;
}
