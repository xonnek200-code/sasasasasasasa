#include "engine.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

/* ------------------------------------------------------------------ tables */
static uint64_t zp[16][128], zside, zcastle[16], zep[8];
static int16_t  pmg[16][128], peg[16][128];
static int8_t   phw[16];
static uint8_t  cmask[128];

static const int8_t kn_off[8] = { -33, -31, -18, -14, 14, 18, 31, 33 };
static const int8_t k_off[8]  = { -17, -16, -15, -1, 1, 15, 16, 17 };
static const int8_t b_off[4]  = { -17, -15, 15, 17 };
static const int8_t r_off[4]  = { -16, -1, 1, 16 };

static const int mat[7] = { 0, 100, 320, 330, 500, 900, 0 };

/* Piece-square tables (rank 8 first, from White's view). Classic "simplified
 * evaluation function" values. Only the king differs between mg and eg. */
static const int8_t pst[7][64] = {
 {0},
 { 0,0,0,0,0,0,0,0, 50,50,50,50,50,50,50,50, 10,10,20,30,30,20,10,10, 5,5,10,25,25,10,5,5,
   0,0,0,20,20,0,0,0, 5,-5,-10,0,0,-10,-5,5, 5,10,10,-20,-20,10,10,5, 0,0,0,0,0,0,0,0 },
 { -50,-40,-30,-30,-30,-30,-40,-50, -40,-20,0,0,0,0,-20,-40, -30,0,10,15,15,10,0,-30, -30,5,15,20,20,15,5,-30,
   -30,0,15,20,20,15,0,-30, -30,5,10,15,15,10,5,-30, -40,-20,0,5,5,0,-20,-40, -50,-40,-30,-30,-30,-30,-40,-50 },
 { -20,-10,-10,-10,-10,-10,-10,-20, -10,0,0,0,0,0,0,-10, -10,0,5,10,10,5,0,-10, -10,5,5,10,10,5,5,-10,
   -10,0,10,10,10,10,0,-10, -10,10,10,10,10,10,10,-10, -10,5,0,0,0,0,5,-10, -20,-10,-10,-10,-10,-10,-10,-20 },
 { 0,0,0,0,0,0,0,0, 5,10,10,10,10,10,10,5, -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5,
   -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5, 0,0,0,5,5,0,0,0 },
 { -20,-10,-10,-5,-5,-10,-10,-20, -10,0,0,0,0,0,0,-10, -10,0,5,5,5,5,0,-10, -5,0,5,5,5,5,0,-5,
   0,0,5,5,5,5,0,-5, -10,5,5,5,5,5,0,-10, -10,0,5,0,0,0,0,-10, -20,-10,-10,-5,-5,-10,-10,-20 },
 { -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20, -10,-20,-20,-20,-20,-20,-20,-10, 20,20,0,0,0,0,20,20, 20,30,10,0,0,10,30,20 }
};
static const int8_t pst_king_eg[64] = {
 -50,-40,-30,-20,-20,-30,-40,-50, -30,-20,-10,0,0,-10,-20,-30, -30,-10,20,30,30,20,-10,-30, -30,-10,30,40,40,30,-10,-30,
 -30,-10,30,40,40,30,-10,-30, -30,-10,20,30,30,20,-10,-30, -30,-30,0,0,0,0,-30,-30, -50,-30,-30,-30,-30,-30,-30,-50 };

static uint64_t rng_state = 0x9E3779B97F4A7C15ULL;
static uint64_t rng(void)
{
    rng_state ^= rng_state >> 12; rng_state ^= rng_state << 25; rng_state ^= rng_state >> 27;
    return rng_state * 0x2545F4914F6CDD1DULL;
}

void eng_init(void)
{
    static int done = 0;
    if (done) return;
    done = 1;
    for (int p = 0; p < 16; p++) for (int s = 0; s < 128; s++) zp[p][s] = rng();
    zside = rng();
    for (int i = 0; i < 16; i++) zcastle[i] = rng();
    for (int i = 0; i < 8; i++) zep[i] = rng();

    for (int c = 0; c < 2; c++)
        for (int t = PAWN; t <= KING; t++) {
            int pc = t | (c << 3);
            for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
                int s = r * 16 + f;
                int idx = c == WHITE ? (7 - r) * 8 + f : r * 8 + f;
                int mg = mat[t] + pst[t][idx];
                int eg = mat[t] + (t == KING ? pst_king_eg[idx] : pst[t][idx]);
                if (c == BLACK) { mg = -mg; eg = -eg; }
                pmg[pc][s] = (int16_t)mg; peg[pc][s] = (int16_t)eg;
            }
            phw[pc] = (t == KNIGHT || t == BISHOP) ? 1 : t == ROOK ? 2 : t == QUEEN ? 4 : 0;
        }
    memset(cmask, 15, sizeof cmask);
    cmask[4] = 12; cmask[0] = 13; cmask[7] = 14;
    cmask[116] = 3; cmask[112] = 7; cmask[119] = 11;
}

/* ---------------------------------------------------------------- position */
static void pos_refresh(Pos *p)
{
    p->key = 0; p->mg = p->eg = p->phase = 0;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int s = r * 16 + f, pc = p->sq[s];
        if (!pc) continue;
        p->key ^= zp[pc][s]; p->mg += pmg[pc][s]; p->eg += peg[pc][s]; p->phase += phw[pc];
        if (TYPE(pc) == KING) p->kingsq[COLOR(pc)] = s;
    }
    if (p->side == BLACK) p->key ^= zside;
    p->key ^= zcastle[p->castle];
    if (p->ep >= 0) p->key ^= zep[FILE_OF(p->ep)];
}

int pos_set_fen(Pos *p, const char *fen)
{
    eng_init();
    memset(p->sq, 0, sizeof p->sq);
    p->side = WHITE; p->ep = -1; p->castle = 0; p->half = 0; p->nply = 0;
    p->kingsq[0] = p->kingsq[1] = -1;
    const char *c = fen;
    int r = 7, f = 0;
    while (*c && *c != ' ') {
        if (*c == '/') { r--; f = 0; }
        else if (*c >= '1' && *c <= '8') f += *c - '0';
        else {
            static const char *pcs = "pnbrqk";
            const char *q = strchr(pcs, tolower((unsigned char)*c));
            if (!q || r < 0 || f > 7) return 0;
            int pc = (int)(q - pcs) + 1;
            if (isupper((unsigned char)*c) == 0) pc |= 8;
            p->sq[r * 16 + f++] = (int8_t)pc;
        }
        c++;
    }
    if (r != 0) return 0;
    while (*c == ' ') c++;
    p->side = (*c == 'b') ? BLACK : WHITE;
    while (*c && *c != ' ') c++;
    while (*c == ' ') c++;
    while (*c && *c != ' ') {
        if (*c == 'K') p->castle |= 1; else if (*c == 'Q') p->castle |= 2;
        else if (*c == 'k') p->castle |= 4; else if (*c == 'q') p->castle |= 8;
        c++;
    }
    while (*c == ' ') c++;
    if (*c && *c != '-' && c[1]) p->ep = (c[1] - '1') * 16 + (c[0] - 'a');
    while (*c && *c != ' ') c++;
    while (*c == ' ') c++;
    if (*c) p->half = atoi(c);
    pos_refresh(p);
    if (p->kingsq[0] < 0 || p->kingsq[1] < 0) return 0;
    return 1;
}

void pos_startpos(Pos *p)
{
    pos_set_fen(p, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

void pos_to_fen(const Pos *p, char *o)
{
    static const char *pcs = " PNBRQK  pnbrqk";
    for (int r = 7; r >= 0; r--) {
        int e = 0;
        for (int f = 0; f < 8; f++) {
            int pc = p->sq[r * 16 + f];
            if (!pc) { e++; continue; }
            if (e) { *o++ = '0' + e; e = 0; }
            *o++ = pcs[pc];
        }
        if (e) *o++ = '0' + e;
        if (r) *o++ = '/';
    }
    *o++ = ' '; *o++ = p->side == WHITE ? 'w' : 'b'; *o++ = ' ';
    if (!p->castle) *o++ = '-';
    else { if (p->castle & 1) *o++ = 'K'; if (p->castle & 2) *o++ = 'Q'; if (p->castle & 4) *o++ = 'k'; if (p->castle & 8) *o++ = 'q'; }
    *o++ = ' ';
    if (p->ep < 0) *o++ = '-'; else { *o++ = 'a' + FILE_OF(p->ep); *o++ = '1' + RANK_OF(p->ep); }
    sprintf(o, " %d %d", p->half, p->nply / 2 + 1);
}

static int attacked(const Pos *p, int sq, int by)
{
    const int8_t *b = p->sq;
    int t;
    if (by == WHITE) {
        t = sq - 15; if (!(t & 0x88) && b[t] == WP) return 1;
        t = sq - 17; if (!(t & 0x88) && b[t] == WP) return 1;
    } else {
        t = sq + 15; if (!(t & 0x88) && b[t] == BP) return 1;
        t = sq + 17; if (!(t & 0x88) && b[t] == BP) return 1;
    }
    int hi = by << 3;
    for (int i = 0; i < 8; i++) {
        t = sq + kn_off[i]; if (!(t & 0x88) && b[t] == (KNIGHT | hi)) return 1;
        t = sq + k_off[i];  if (!(t & 0x88) && b[t] == (KING | hi)) return 1;
    }
    for (int i = 0; i < 4; i++) {
        t = sq + b_off[i];
        while (!(t & 0x88)) { int x = b[t]; if (x) { if (x == (BISHOP | hi) || x == (QUEEN | hi)) return 1; break; } t += b_off[i]; }
        t = sq + r_off[i];
        while (!(t & 0x88)) { int x = b[t]; if (x) { if (x == (ROOK | hi) || x == (QUEEN | hi)) return 1; break; } t += r_off[i]; }
    }
    return 0;
}

int in_check(const Pos *p) { return attacked(p, p->kingsq[p->side], p->side ^ 1); }

/* ---------------------------------------------------------------- movegen */
#define ADD(f, t, pr, fl) (ml[n++] = MV(f, t, pr, fl))

static int gen_moves(const Pos *p, Move *ml, int caps)
{
    int n = 0, us = p->side;
    const int8_t *b = p->sq;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int s = r * 16 + f, pc = b[s];
        if (!pc || COLOR(pc) != us) continue;
        switch (TYPE(pc)) {
        case PAWN: {
            int dir = us == WHITE ? 16 : -16, start = us == WHITE ? 1 : 6, last = us == WHITE ? 6 : 1;
            int t = s + dir;
            if (!b[t]) {
                if (r == last) {
                    ADD(s, t, QUEEN, 0);
                    if (!caps) { ADD(s, t, KNIGHT, 0); ADD(s, t, ROOK, 0); ADD(s, t, BISHOP, 0); }
                } else if (!caps) {
                    ADD(s, t, 0, 0);
                    if (r == start && !b[t + dir]) ADD(s, t + dir, 0, F_DPUSH);
                }
            }
            for (int c = -1; c <= 1; c += 2) {
                int t2 = s + dir + c;
                if (t2 & 0x88) continue;
                if (b[t2] && COLOR(b[t2]) != us) {
                    if (r == last) {
                        ADD(s, t2, QUEEN, F_CAP);
                        if (!caps) { ADD(s, t2, KNIGHT, F_CAP); ADD(s, t2, ROOK, F_CAP); ADD(s, t2, BISHOP, F_CAP); }
                    } else ADD(s, t2, 0, F_CAP);
                } else if (t2 == p->ep) ADD(s, t2, 0, F_EP | F_CAP);
            }
            break; }
        case KNIGHT: case KING: {
            const int8_t *off = TYPE(pc) == KNIGHT ? kn_off : k_off;
            for (int i = 0; i < 8; i++) {
                int t = s + off[i];
                if (t & 0x88) continue;
                if (!b[t]) { if (!caps) ADD(s, t, 0, 0); }
                else if (COLOR(b[t]) != us) ADD(s, t, 0, F_CAP);
            }
            break; }
        default: {
            int ty = TYPE(pc);
            for (int pass = 0; pass < 2; pass++) {
                if (pass == 0 && ty == ROOK) continue;     /* bishop dirs */
                if (pass == 1 && ty == BISHOP) continue;   /* rook dirs   */
                const int8_t *off = pass == 0 ? b_off : r_off;
                for (int i = 0; i < 4; i++) {
                    int t = s + off[i];
                    while (!(t & 0x88)) {
                        if (!b[t]) { if (!caps) ADD(s, t, 0, 0); }
                        else { if (COLOR(b[t]) != us) ADD(s, t, 0, F_CAP); break; }
                        t += off[i];
                    }
                }
            }
            break; }
        }
    }
    if (!caps) {
        if (us == WHITE) {
            if ((p->castle & 1) && !b[5] && !b[6] && !attacked(p, 4, BLACK) && !attacked(p, 5, BLACK)) ADD(4, 6, 0, F_CASTLE);
            if ((p->castle & 2) && !b[3] && !b[2] && !b[1] && !attacked(p, 4, BLACK) && !attacked(p, 3, BLACK)) ADD(4, 2, 0, F_CASTLE);
        } else {
            if ((p->castle & 4) && !b[117] && !b[118] && !attacked(p, 116, WHITE) && !attacked(p, 117, WHITE)) ADD(116, 118, 0, F_CASTLE);
            if ((p->castle & 8) && !b[115] && !b[114] && !b[113] && !attacked(p, 116, WHITE) && !attacked(p, 115, WHITE)) ADD(116, 114, 0, F_CASTLE);
        }
    }
    return n;
}

/* ---------------------------------------------------------- make / unmake */
static inline void put(Pos *p, int s, int pc)
{ p->sq[s] = (int8_t)pc; p->key ^= zp[pc][s]; p->mg += pmg[pc][s]; p->eg += peg[pc][s]; p->phase += phw[pc]; }
static inline void del(Pos *p, int s)
{ int pc = p->sq[s]; p->sq[s] = 0; p->key ^= zp[pc][s]; p->mg -= pmg[pc][s]; p->eg -= peg[pc][s]; p->phase -= phw[pc]; }

static inline void save(Pos *p, Move m)
{
    Undo *u = &p->st[p->nply++];
    u->move = m; u->castle = (uint8_t)p->castle; u->half = (uint8_t)p->half; u->ep = (int8_t)p->ep;
    u->key = p->key; u->mg = (int16_t)p->mg; u->eg = (int16_t)p->eg; u->phase = (int16_t)p->phase;
}

int make_move(Pos *p, Move m)
{
    int from = M_FROM(m), to = M_TO(m), promo = M_PROMO(m), fl = M_FLAGS(m);
    int us = p->side, pc = p->sq[from], cap = p->sq[to];
    save(p, m);
    p->st[p->nply - 1].cap = (uint8_t)cap;
    if (p->ep >= 0) p->key ^= zep[FILE_OF(p->ep)];
    p->ep = -1;
    p->key ^= zcastle[p->castle];
    p->half++;
    if (TYPE(pc) == PAWN || cap) p->half = 0;
    if (fl & F_EP) del(p, to + (us == WHITE ? -16 : 16));
    if (cap) del(p, to);
    del(p, from);
    put(p, to, promo ? (promo | (us << 3)) : pc);
    if (fl & F_CASTLE) {
        int base = us == WHITE ? 0 : 112;
        if (to == base + 6) { del(p, base + 7); put(p, base + 5, ROOK | (us << 3)); }
        else                { del(p, base + 0); put(p, base + 3, ROOK | (us << 3)); }
    }
    if (fl & F_DPUSH) { p->ep = (from + to) / 2; p->key ^= zep[FILE_OF(p->ep)]; }
    p->castle &= cmask[from] & cmask[to];
    p->key ^= zcastle[p->castle];
    p->key ^= zside;
    p->side ^= 1;
    if (TYPE(pc) == KING) p->kingsq[us] = to;
    if (attacked(p, p->kingsq[us], us ^ 1)) { unmake_move(p, m); return 0; }
    return 1;
}

void unmake_move(Pos *p, Move m)
{
    const Undo *u = &p->st[--p->nply];
    int from = M_FROM(m), to = M_TO(m), fl = M_FLAGS(m), us = p->side ^ 1;
    int pc = p->sq[to];
    if (M_PROMO(m)) pc = PAWN | (us << 3);
    p->sq[from] = (int8_t)pc;
    p->sq[to] = (int8_t)u->cap;
    if (fl & F_EP) p->sq[to + (us == WHITE ? -16 : 16)] = (int8_t)(PAWN | ((us ^ 1) << 3));
    if (fl & F_CASTLE) {
        int base = us == WHITE ? 0 : 112;
        if (to == base + 6) { p->sq[base + 7] = (int8_t)(ROOK | (us << 3)); p->sq[base + 5] = 0; }
        else                { p->sq[base + 0] = (int8_t)(ROOK | (us << 3)); p->sq[base + 3] = 0; }
    }
    p->side = us; p->ep = u->ep; p->castle = u->castle; p->half = u->half;
    p->key = u->key; p->mg = u->mg; p->eg = u->eg; p->phase = u->phase;
    if (TYPE(pc) == KING) p->kingsq[us] = from;
}

static void make_null(Pos *p)
{
    save(p, NOMOVE);
    if (p->ep >= 0) p->key ^= zep[FILE_OF(p->ep)];
    p->ep = -1; p->key ^= zside; p->side ^= 1; p->half++;
}
static void unmake_null(Pos *p)
{
    const Undo *u = &p->st[--p->nply];
    p->side ^= 1; p->ep = u->ep; p->half = u->half; p->key = u->key;
}

int gen_legal(Pos *p, Move *out)
{
    Move tmp[MAX_MOVES];
    int n = gen_moves(p, tmp, 0), k = 0;
    for (int i = 0; i < n; i++)
        if (make_move(p, tmp[i])) { unmake_move(p, tmp[i]); out[k++] = tmp[i]; }
    return k;
}

uint64_t perft(Pos *p, int depth)
{
    Move ml[MAX_MOVES];
    int n = gen_moves(p, ml, 0);
    uint64_t total = 0;
    for (int i = 0; i < n; i++) {
        if (!make_move(p, ml[i])) continue;
        total += depth <= 1 ? 1 : perft(p, depth - 1);
        unmake_move(p, ml[i]);
    }
    return total;
}

static int is_repetition(const Pos *p, int need)
{
    int count = 0;
    for (int i = p->nply - 2; i >= 0 && i >= p->nply - p->half; i -= 2)
        if (p->st[i].key == p->key && ++count >= need) return 1;
    return 0;
}

GameStatus game_status(Pos *p)
{
    Move ml[MAX_MOVES];
    if (gen_legal(p, ml) == 0) return in_check(p) ? ST_CHECKMATE : ST_STALEMATE;
    if (p->half >= 100) return ST_FIFTY;
    if (is_repetition(p, 2)) return ST_REPETITION;
    int minors = 0;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int t = TYPE(p->sq[r * 16 + f]);
        if (t == PAWN || t == ROOK || t == QUEEN) return ST_PLAYING;
        if (t == KNIGHT || t == BISHOP) minors++;
    }
    return minors <= 1 ? ST_MATERIAL : ST_PLAYING;
}

/* --------------------------------------------------------------- notation */
void move_to_uci(Move m, char *o)
{
    o[0] = 'a' + FILE_OF(M_FROM(m)); o[1] = '1' + RANK_OF(M_FROM(m));
    o[2] = 'a' + FILE_OF(M_TO(m));   o[3] = '1' + RANK_OF(M_TO(m));
    int k = 4;
    if (M_PROMO(m)) o[k++] = " pnbrqk"[M_PROMO(m)] ;
    o[k] = 0;
}

void move_to_san(Pos *p, Move m, char *o, int suffix)
{
    int from = M_FROM(m), to = M_TO(m), pc = p->sq[from], ty = TYPE(pc), k = 0;
    if (M_FLAGS(m) & F_CASTLE) {
        strcpy(o, FILE_OF(to) == 6 ? "O-O" : "O-O-O"); k = (int)strlen(o);
    } else {
        if (ty == PAWN) {
            if (M_FLAGS(m) & F_CAP) { o[k++] = 'a' + FILE_OF(from); o[k++] = 'x'; }
        } else {
            o[k++] = " PNBRQK"[ty];
            Move ml[MAX_MOVES];
            int n = gen_legal(p, ml), file_dup = 0, rank_dup = 0, any = 0;
            for (int i = 0; i < n; i++) {
                int f2 = M_FROM(ml[i]);
                if (f2 == from || M_TO(ml[i]) != to || p->sq[f2] != pc) continue;
                any = 1;
                if (FILE_OF(f2) == FILE_OF(from)) file_dup = 1;
                if (RANK_OF(f2) == RANK_OF(from)) rank_dup = 1;
            }
            if (any) {
                if (!file_dup) o[k++] = 'a' + FILE_OF(from);
                else if (!rank_dup) o[k++] = '1' + RANK_OF(from);
                else { o[k++] = 'a' + FILE_OF(from); o[k++] = '1' + RANK_OF(from); }
            }
            if (M_FLAGS(m) & F_CAP) o[k++] = 'x';
        }
        o[k++] = 'a' + FILE_OF(to); o[k++] = '1' + RANK_OF(to);
        if (M_PROMO(m)) { o[k++] = '='; o[k++] = " PNBRQK"[M_PROMO(m)]; }
    }
    o[k] = 0;
    if (suffix && make_move(p, m)) {
        if (in_check(p)) {
            Move ml[MAX_MOVES];
            o[k++] = gen_legal(p, ml) ? '+' : '#';
            o[k] = 0;
        }
        unmake_move(p, m);
    }
}

static void san_clean(const char *in, char *out)
{
    int k = 0;
    if (!strncmp(in, "0-0-0", 5)) { strcpy(out, "O-O-O"); return; }
    if (!strncmp(in, "0-0", 3))   { strcpy(out, "O-O"); return; }
    for (; *in && k < 15; in++) {
        if (*in == '+' || *in == '#' || *in == '!' || *in == '?' || *in == '=' || *in == '-' || *in == 'x' || *in == ':') {
            if (*in == '-' && (in[1] == 'O' || in[-1] == 'O')) { out[k++] = '-'; }
            continue;
        }
        out[k++] = *in;
    }
    out[k] = 0;
    if (out[0] == 'P') memmove(out, out + 1, strlen(out));
}

Move san_to_move(Pos *p, const char *tok)
{
    char want[16], have[16], raw[16];
    san_clean(tok, want);
    Move ml[MAX_MOVES];
    int n = gen_legal(p, ml);
    for (int i = 0; i < n; i++) {
        move_to_san(p, ml[i], raw, 0);
        san_clean(raw, have);
        if (!strcmp(want, have)) return ml[i];
    }
    return NOMOVE;
}

/* ------------------------------------------------------------------- eval */
int eng_eval(const Pos *p)
{
    int ph = p->phase > 24 ? 24 : p->phase;
    int s = (p->mg * ph + p->eg * (24 - ph)) / 24;
    return (p->side == WHITE ? s : -s) + 10;
}

/* ----------------------------------------------------------------- search */
typedef struct { uint64_t key; Move move; int16_t score; uint8_t depth, flag; } TTE;  /* 16 bytes */
enum { TT_EXACT = 0, TT_LOWER, TT_UPPER };

volatile int eng_stop;
static TTE   *tt; static uint32_t tt_mask;
static Move   killers[MAX_PLY + 4][2];
static int    history[16][128];
static Move   pv_tab[MAX_PLY + 2][MAX_PLY + 2];
static int    pv_len[MAX_PLY + 2];
static uint64_t nodes;
static uint32_t t_start, t_limit;
static int    stopped;
static Move   root_best;

int eng_set_hash(int mb)
{
    free(tt); tt = NULL; tt_mask = 0;
    for (; mb >= 1; mb /= 2) {
        uint32_t n = 1024;
        while ((uint64_t)n * 2 * sizeof(TTE) <= (uint64_t)mb * 1024 * 1024) n *= 2;
        tt = (TTE *)calloc(n, sizeof(TTE));
        if (tt) { tt_mask = n - 1; return mb; }
    }
    tt = (TTE *)calloc(1024, sizeof(TTE)); tt_mask = 1023;
    return 0;
}

void eng_new_game(void)
{
    if (tt) memset(tt, 0, (size_t)(tt_mask + 1) * sizeof(TTE));
    memset(history, 0, sizeof history);
    memset(killers, 0, sizeof killers);
}

static inline int score_to_tt(int s, int ply)   { return s > MATE_SCORE - 200 ? s + ply : s < -MATE_SCORE + 200 ? s - ply : s; }
static inline int score_from_tt(int s, int ply) { return s > MATE_SCORE - 200 ? s - ply : s < -MATE_SCORE + 200 ? s + ply : s; }

static inline void check_time(void)
{
    if (eng_stop || (t_limit && eng_now_ms() - t_start >= t_limit)) stopped = 1;
}

static int move_score(const Pos *p, Move m, Move ttm, int ply)
{
    if (m == ttm) return 1000000;
    int fl = M_FLAGS(m);
    if (fl & F_CAP) {
        int victim = (fl & F_EP) ? PAWN : TYPE(p->sq[M_TO(m)]);
        return 100000 + victim * 16 - TYPE(p->sq[M_FROM(m)]) + (M_PROMO(m) ? 50 : 0);
    }
    if (M_PROMO(m)) return 90000 + M_PROMO(m);
    if (m == killers[ply][0]) return 80000;
    if (m == killers[ply][1]) return 79000;
    return history[p->sq[M_FROM(m)]][M_TO(m)];
}

static int qsearch(Pos *p, int alpha, int beta, int ply)
{
    if ((++nodes & 2047) == 0) check_time();
    if (stopped) return 0;
    int stand = eng_eval(p);
    if (ply >= MAX_PLY) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    Move ml[MAX_MOVES]; int sc[MAX_MOVES];
    int n = gen_moves(p, ml, 1);
    for (int i = 0; i < n; i++) sc[i] = move_score(p, ml[i], NOMOVE, ply);
    for (int i = 0; i < n; i++) {
        int b = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
        Move m = ml[b]; ml[b] = ml[i]; sc[b] = sc[i];
        if (stand + 200 + mat[M_FLAGS(m) & F_EP ? PAWN : TYPE(p->sq[M_TO(m)])] < alpha && !M_PROMO(m)) continue; /* delta prune */
        if (!make_move(p, m)) continue;
        int s = -qsearch(p, -beta, -alpha, ply + 1);
        unmake_move(p, m);
        if (stopped) return 0;
        if (s >= beta) return s;
        if (s > alpha) alpha = s;
    }
    return alpha;
}

static int has_pieces(const Pos *p, int side)
{
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int pc = p->sq[r * 16 + f];
        if (pc && COLOR(pc) == side && TYPE(pc) >= KNIGHT && TYPE(pc) <= QUEEN) return 1;
    }
    return 0;
}

static int negamax(Pos *p, int depth, int alpha, int beta, int ply, int allow_null)
{
    pv_len[ply] = ply;
    if ((++nodes & 2047) == 0) check_time();
    if (stopped) return 0;
    int pv_node = beta - alpha > 1;
    if (ply > 0) {
        if (p->half >= 100 || is_repetition(p, 1)) return 0;
        if (ply >= MAX_PLY) return eng_eval(p);
        /* mate distance pruning */
        if (alpha < -MATE_SCORE + ply) alpha = -MATE_SCORE + ply;
        if (beta > MATE_SCORE - ply - 1) beta = MATE_SCORE - ply - 1;
        if (alpha >= beta) return alpha;
    }
    int chk = in_check(p);
    if (chk && ply < MAX_PLY - 8) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta, ply);

    Move ttm = NOMOVE;
    TTE *e = &tt[p->key & tt_mask];
    if (e->key == p->key) {
        ttm = e->move;
        if (!pv_node && ply > 0 && e->depth >= depth) {
            int s = score_from_tt(e->score, ply);
            if (e->flag == TT_EXACT || (e->flag == TT_LOWER && s >= beta) || (e->flag == TT_UPPER && s <= alpha)) return s;
        }
    }

    if (allow_null && !pv_node && !chk && depth >= 3 && has_pieces(p, p->side) && eng_eval(p) >= beta) {
        make_null(p);
        int s = -negamax(p, depth - 3 - depth / 6, -beta, -beta + 1, ply + 1, 0);
        unmake_null(p);
        if (stopped) return 0;
        if (s >= beta) return s >= MATE_SCORE - 200 ? beta : s;
    }

    Move ml[MAX_MOVES]; int sc[MAX_MOVES];
    int n = gen_moves(p, ml, 0);
    for (int i = 0; i < n; i++) sc[i] = move_score(p, ml[i], ttm, ply);

    int best = -MATE_SCORE, legal = 0, orig_alpha = alpha;
    Move best_move = NOMOVE;
    for (int i = 0; i < n; i++) {
        int b = i;
        for (int j = i + 1; j < n; j++) if (sc[j] > sc[b]) b = j;
        Move m = ml[b]; ml[b] = ml[i]; sc[b] = sc[i];
        int quiet = !(M_FLAGS(m) & F_CAP) && !M_PROMO(m);
        int pc = p->sq[M_FROM(m)];
        if (!make_move(p, m)) continue;
        legal++;
        int s, gives_check = in_check(p);
        if (legal == 1) s = -negamax(p, depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int red = 0;
            if (depth >= 3 && legal > 3 && quiet && !chk && !gives_check) red = 1 + (legal > 8) + (depth > 6);
            s = -negamax(p, depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && red) s = -negamax(p, depth - 1, -alpha - 1, -alpha, ply + 1, 1);
            if (s > alpha && s < beta) s = -negamax(p, depth - 1, -beta, -alpha, ply + 1, 1);
        }
        unmake_move(p, m);
        if (stopped) return 0;
        if (s > best) {
            best = s; best_move = m;
            if (s > alpha) {
                alpha = s;
                pv_tab[ply][ply] = m;
                for (int k = ply + 1; k < pv_len[ply + 1]; k++) pv_tab[ply][k] = pv_tab[ply + 1][k];
                pv_len[ply] = pv_len[ply + 1] > ply + 1 ? pv_len[ply + 1] : ply + 1;
                if (ply == 0) root_best = m;
                if (s >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) { killers[ply][1] = killers[ply][0]; killers[ply][0] = m; }
                        history[pc][M_TO(m)] += depth * depth;
                        if (history[pc][M_TO(m)] > 60000) for (int a = 0; a < 16; a++) for (int c = 0; c < 128; c++) history[a][c] >>= 1;
                    }
                    break;
                }
            }
        }
    }
    if (!legal) return chk ? -MATE_SCORE + ply : 0;

    if (e->key != p->key || depth >= e->depth) {
        e->key = p->key; e->move = best_move; e->depth = (uint8_t)depth;
        e->score = (int16_t)score_to_tt(best, ply);
        e->flag = best >= beta ? TT_LOWER : best > orig_alpha ? TT_EXACT : TT_UPPER;
    }
    return best;
}

Move eng_search(Pos *p, const Limits *lim, volatile Info *info)
{
    eng_init();
    if (!tt) eng_set_hash(8);
    memset(killers, 0, sizeof killers);
    for (int a = 0; a < 16; a++) for (int c = 0; c < 128; c++) history[a][c] >>= 2;
    nodes = 0; stopped = 0; eng_stop = 0; root_best = NOMOVE;
    t_start = eng_now_ms(); t_limit = lim->time_ms;
    info->depth = 0; info->score = 0; info->nodes = 0; info->ms = 0; info->best = NOMOVE; info->pvlen = 0;

    Move legal[MAX_MOVES];
    int nl = gen_legal(p, legal);
    if (nl == 0) return NOMOVE;
    Move best = legal[0];
    int maxd = lim->max_depth < 1 ? 1 : lim->max_depth >= MAX_PLY ? MAX_PLY - 1 : lim->max_depth;

    for (int d = 1; d <= maxd; d++) {
        root_best = NOMOVE;
        int s = negamax(p, d, -MATE_SCORE - 1, MATE_SCORE + 1, 0, 0);
        if (stopped && root_best == NOMOVE) break;
        if (root_best != NOMOVE) best = root_best;
        if (!stopped) {
            info->depth = d; info->score = s; info->best = best; info->nodes = nodes;
            info->ms = eng_now_ms() - t_start;
            int len = pv_len[0] < MAX_PLY ? pv_len[0] : MAX_PLY - 1;
            for (int i = 0; i < len; i++) info->pv[i] = pv_tab[0][i];
            info->pvlen = len;
            if (info->pv[0] != best) { info->pv[0] = best; info->pvlen = 1; }
        }
        if (stopped) break;
        if (nl == 1 && t_limit) break;
        if (t_limit && (eng_now_ms() - t_start) * 2 >= t_limit) break;   /* next depth rarely finishes */
        if (IS_MATE_SCORE(s) && d >= 4) break;
    }
    info->best = best; info->nodes = nodes; info->ms = eng_now_ms() - t_start;
    return best;
}
