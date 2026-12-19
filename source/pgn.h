#ifndef PGN_H
#define PGN_H
#include "engine.h"

typedef struct {
    char white[48], black[48], event[64], result[12], date[16], fen[100];
} PgnTags;

/* Find game start offsets (lines beginning with "[Event "). Returns count. */
int pgn_index(const char *buf, size_t len, size_t *offsets, int max_games);

/* Parse one game in buf[start,end). Fills tags and moves[]; `scratch` is used as
 * working position. Returns the number of plies parsed (stops at first illegal token). */
int pgn_parse(const char *buf, size_t start, size_t end, PgnTags *tags,
              Move *moves, int max_moves, Pos *scratch);

/* Peek at tags only (cheap), for building a game list. */
void pgn_tags(const char *buf, size_t start, size_t end, PgnTags *tags);
#endif
