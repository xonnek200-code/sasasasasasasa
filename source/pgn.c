#include "pgn.h"
#include <string.h>
#include <ctype.h>

int pgn_index(const char *buf, size_t len, size_t *off, int max)
{
    int n = 0;
    for (size_t i = 0; i < len && n < max; i++) {
        if ((i == 0 || buf[i - 1] == '\n') && len - i > 7 && !memcmp(buf + i, "[Event ", 7)) off[n++] = i;
    }
    if (n == 0 && len > 0) off[n++] = 0;   /* bare movetext file */
    return n;
}

static void tag_copy(char *dst, size_t cap, const char *v, const char *end)
{
    size_t k = 0;
    while (v < end && *v != '"' && k + 1 < cap) dst[k++] = *v++;
    dst[k] = 0;
}

/* returns offset of the first byte after the tag section */
static size_t read_tags(const char *buf, size_t s, size_t e, PgnTags *t)
{
    memset(t, 0, sizeof *t);
    strcpy(t->white, "?"); strcpy(t->black, "?"); strcpy(t->result, "*");
    size_t i = s;
    while (i < e) {
        while (i < e && isspace((unsigned char)buf[i])) i++;
        if (i >= e || buf[i] != '[') break;
        size_t ls = i;
        while (i < e && buf[i] != '\n') i++;
        const char *q = memchr(buf + ls, '"', i - ls);
        if (q) {
            q++;
            if (!strncmp(buf + ls + 1, "White ", 6)) tag_copy(t->white, sizeof t->white, q, buf + i);
            else if (!strncmp(buf + ls + 1, "Black ", 6)) tag_copy(t->black, sizeof t->black, q, buf + i);
            else if (!strncmp(buf + ls + 1, "Event ", 6)) tag_copy(t->event, sizeof t->event, q, buf + i);
            else if (!strncmp(buf + ls + 1, "Result ", 7)) tag_copy(t->result, sizeof t->result, q, buf + i);
            else if (!strncmp(buf + ls + 1, "Date ", 5)) tag_copy(t->date, sizeof t->date, q, buf + i);
            else if (!strncmp(buf + ls + 1, "FEN ", 4)) tag_copy(t->fen, sizeof t->fen, q, buf + i);
        }
    }
    return i;
}

void pgn_tags(const char *buf, size_t s, size_t e, PgnTags *t) { read_tags(buf, s, e, t); }

int pgn_parse(const char *buf, size_t s, size_t e, PgnTags *tags, Move *moves, int maxm, Pos *pos)
{
    size_t i = read_tags(buf, s, e, tags);
    if (tags->fen[0]) { if (!pos_set_fen(pos, tags->fen)) pos_startpos(pos); }
    else pos_startpos(pos);
    int n = 0, depth = 0;
    while (i < e && n < maxm) {
        char c = buf[i];
        if (isspace((unsigned char)c)) { i++; continue; }
        if (c == '{') { while (i < e && buf[i] != '}') i++; i++; continue; }
        if (c == ';') { while (i < e && buf[i] != '\n') i++; continue; }
        if (c == '(') { depth++; i++; continue; }
        if (c == ')') { if (depth) depth--; i++; continue; }
        if (c == '$') { i++; while (i < e && isdigit((unsigned char)buf[i])) i++; continue; }
        char tok[24]; int k = 0;
        while (i < e && !isspace((unsigned char)buf[i]) && !strchr("{}();", buf[i])) { if (k < 23) tok[k++] = buf[i]; i++; }
        tok[k] = 0;
        if (depth) continue;                                  /* skip variations */
        if (!strcmp(tok, "1-0") || !strcmp(tok, "0-1") || !strcmp(tok, "1/2-1/2") || !strcmp(tok, "*")) break;
        char *t = tok;
        while (isdigit((unsigned char)*t)) t++;               /* strip move number "12." / "12..." */
        if (t != tok && *t != '.') continue;                  /* a bare number */
        while (*t == '.') t++;
        if (!*t) continue;
        Move m = san_to_move(pos, t);
        if (m == NOMOVE || !make_move(pos, m)) break;
        moves[n++] = m;
    }
    return n;
}
