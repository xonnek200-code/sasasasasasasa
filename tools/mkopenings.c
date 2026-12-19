/* Host tool: builds data/openings.bin from En Croissant's src-tauri/data/{a..e}.tsv */
#include "../source/engine.h"
#include "../source/pgn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
uint32_t eng_now_ms(void) { return 0; }
typedef struct { uint64_t key; uint32_t off; } Ent;
static int cmp(const void *a, const void *b) { uint64_t x = ((const Ent *)a)->key, y = ((const Ent *)b)->key; return x < y ? -1 : x > y; }
static void w32(FILE *f, uint32_t v) { fputc(v >> 24, f); fputc(v >> 16, f); fputc(v >> 8, f); fputc(v, f); }
int main(int argc, char **argv)
{
    eng_init();
    static Ent ents[8000]; int n = 0;
    static char strs[400000]; uint32_t sl = 0;
    static Pos pos;
    for (int a = 2; a < argc; a++) {
        FILE *f = fopen(argv[a], "r"); if (!f) { perror(argv[a]); return 1; }
        char line[1024]; int first = 1, bad = 0;
        while (fgets(line, sizeof line, f)) {
            if (first) { first = 0; continue; }
            char *eco = strtok(line, "\t"), *name = strtok(NULL, "\t"), *pgn = strtok(NULL, "\r\n");
            if (!eco || !name || !pgn) continue;
            pos_startpos(&pos);
            char *p = pgn, *tok; int ok = 1;
            char *save; 
            for (tok = strtok_r(p, " ", &save); tok; tok = strtok_r(NULL, " ", &save)) {
                char *t = tok; if (strchr(t, '.')) { t = strrchr(t, '.') + 1; if (!*t) continue; }
                Move m = san_to_move(&pos, t);
                if (!m || !make_move(&pos, m)) { ok = 0; break; }
            }
            if (!ok) { bad++; continue; }
            int dup = 0; for (int i = 0; i < n; i++) if (ents[i].key == pos.key) { dup = 1; break; }
            if (dup) continue;
            ents[n].key = pos.key; ents[n].off = sl; n++;
            sl += (uint32_t)sprintf(strs + sl, "%s %s", eco, name) + 1;
        }
        fclose(f); fprintf(stderr, "%s: %d unparsable\n", argv[a], bad);
    }
    qsort(ents, n, sizeof(Ent), cmp);
    FILE *o = fopen(argv[1], "wb");
    fwrite("OPN1", 1, 4, o); w32(o, n); w32(o, 12 + n * 12);
    for (int i = 0; i < n; i++) { w32(o, (uint32_t)(ents[i].key >> 32)); w32(o, (uint32_t)ents[i].key); w32(o, ents[i].off); }
    fwrite(strs, 1, sl, o); fclose(o);
    fprintf(stderr, "wrote %d positions, %u bytes of names\n", n, sl);
    return 0;
}
