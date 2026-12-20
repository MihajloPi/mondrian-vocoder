/* Streaming latency: speech -> tx -> rx with no channel, in small blocks, the
 * way a live program would run it. Writes the speech that comes out and, for
 * every block, how many modem and speech samples had been produced by then.
 * tools/latency.py turns that into numbers.
 * usage: latency_test WEIGHTS speech16k.raw(f32) BLOCK out.raw counts.txt */
#include "mondrian.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    if (argc < 6) return 1;
    int block = atoi(argv[3]);
    mondrian_t *m = mondrian_open(argv[1]);
    FILE *f = fopen(argv[2], "rb"), *o = fopen(argv[4], "wb"), *c = fopen(argv[5], "w");
    if (!m || !f || !o || !c || block < 1 || block > 4096) return 1;
    static float sp[4096], md[4096 + 1024], out[MONDRIAN_RX_MAX_OUT(4096 + 1024)];
    long in = 0, modem = 0, speech = 0;
    while (fread(sp, 4, (size_t)block, f) == (size_t)block) {
        int n = mondrian_tx(m, sp, block, md);
        int k = mondrian_rx(m, md, n, out);
        fwrite(out, 4, (size_t)k, o);
        in += block; modem += n; speech += k;
        fprintf(c, "%ld %ld %ld\n", in, modem, speech);
    }
    return 0;
}
