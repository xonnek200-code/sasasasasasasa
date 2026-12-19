/* Wii Croissant - chess core + search.
 * Portable C99, no libogc dependencies (so it can be unit-tested on a PC).
 *
 * Board: 0x88 mailbox. Broadway (the Wii CPU) is a 32-bit PowerPC, so 64-bit
 * bitboards cost two instructions per op and have no fast bit-scan; a 0x88
 * mailbox with 8-bit squares is the faster fit for this CPU.
 */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdint.h>
#include <stddef.h>

enum { WHITE = 0, BLACK = 1 };
enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
enum { WP = 1, WN, WB, WR, WQ, WK, BP = 9, BN, BB, BR, BQ, BK };

#define TYPE(p)    ((p) & 7)
#define COLOR(p)   ((p) >> 3)
#define SQ(f, r)   ((r) * 16 + (f))
#define FILE_OF(s) ((s) & 7)
#define RANK_OF(s) ((s) >> 4)

typedef uint32_t Move;               /* from | to<<8 | promo<<16 | flags<<24 */
#define NOMOVE 0u
#define MV(f, t, p, fl) ((Move)((f) | ((t) << 8) | ((p) << 16) | ((uint32_t)(fl) << 24)))
#define M_FROM(m)  ((int)((m) & 0xFF))
#define M_TO(m)    ((int)(((m) >> 8) & 0xFF))
#define M_PROMO(m) ((int)(((m) >> 16) & 0xFF))
#define M_FLAGS(m) ((int)((m) >> 24))
enum { F_CAP = 1, F_EP = 2, F_DPUSH = 4, F_CASTLE = 8 };

#define MAX_GAME 1000   /* max plies kept in a Pos history */
#define MAX_MOVES 256
#define MAX_PLY 64

typedef struct {
    Move     move;
    uint8_t  cap, castle, half;
    int8_t   ep;
    uint64_t key;
    int16_t  mg, eg, phase;
} Undo;

typedef struct {
    int8_t   sq[128];
    int      side, ep, castle, half, nply;
    int      kingsq[2];
    uint64_t key;
    int      mg, eg, phase;
    Undo     st[MAX_GAME + MAX_PLY + 4];
} Pos;

typedef enum {
    ST_PLAYING = 0, ST_CHECKMATE, ST_STALEMATE, ST_FIFTY, ST_REPETITION, ST_MATERIAL
} GameStatus;

/* ---- position ---- */
void eng_init(void);                      /* call once */
void pos_startpos(Pos *p);
int  pos_set_fen(Pos *p, const char *fen);   /* 1 on success */
void pos_to_fen(const Pos *p, char *out);    /* needs >= 100 bytes */
int  in_check(const Pos *p);
int  gen_legal(Pos *p, Move *out);           /* returns count */
int  make_move(Pos *p, Move m);              /* 1 if legal and played, else 0 (position unchanged) */
void unmake_move(Pos *p, Move m);
GameStatus game_status(Pos *p);
uint64_t perft(Pos *p, int depth);

/* ---- notation ---- */
void move_to_uci(Move m, char *out);              /* needs >= 6 bytes */
void move_to_san(Pos *p, Move m, char *out, int with_suffix); /* needs >= 12 bytes */
Move san_to_move(Pos *p, const char *tok);        /* NOMOVE if no match */

/* ---- search ---- */
typedef struct {
    int      max_depth;     /* 1..MAX_PLY-1 */
    uint32_t time_ms;       /* 0 = unlimited (depth only) */
} Limits;

typedef struct {
    int      depth, score;  /* score in centipawns, side-to-move POV */
    uint64_t nodes;
    uint32_t ms;
    Move     best;
    Move     pv[MAX_PLY];
    int      pvlen;
} Info;

extern volatile int eng_stop;                 /* set to 1 from another thread to abort */
extern uint32_t eng_now_ms(void);             /* supplied by the platform */
int  eng_set_hash(int megabytes);             /* returns MB actually allocated (0 = tiny fallback) */
void eng_new_game(void);
Move eng_search(Pos *p, const Limits *lim, volatile Info *info);
int  eng_eval(const Pos *p);                  /* static eval, side-to-move POV */

#define MATE_SCORE 30000
#define IS_MATE_SCORE(s) ((s) > MATE_SCORE - 200 || (s) < -MATE_SCORE + 200)

#endif
