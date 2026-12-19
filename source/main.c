/* Wii Croissant - a chess GUI for the Wii inspired by En Croissant.
 * Play the built-in engine, play other people online (see server/), or review/analyse PGN games.
 * Look and feel: the Wii Menu.  GPL-3.0-or-later. */
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <math.h>
#include <ctype.h>
#include <time.h>

#include "gfx.h"
#include "engine.h"
#include "pgn.h"
#include "openings.h"
#include "netclient.h"
#include "openings_bin.h"
#include "sample_bin.h"

u32 eng_now_ms(void) { return (u32)ticks_to_millisecs(gettime()); }

/* ------------------------------------------------------------- colours */
#define C_WHITE   RGBA(0xFF, 0xFF, 0xFF, 0xFF)
#define C_INK     RGBA(0x5C, 0x61, 0x68, 0xFF)     /* main grey text, like the Wii Menu */
#define C_INK_D   RGBA(0x3E, 0x42, 0x48, 0xFF)
#define C_DIM     RGBA(0x95, 0x9B, 0xA1, 0xFF)
#define C_BLUE    RGBA(0x2A, 0x93, 0xD8, 0xFF)
#define C_RED     RGBA(0xD9, 0x4A, 0x4A, 0xFF)
#define C_SQ_L    RGBA(0xEE, 0xF3, 0xF8, 0xFF)
#define C_SQ_D    RGBA(0x86, 0xAE, 0xD2, 0xFF)
#define C_LAST    RGBA(0xFF, 0xD8, 0x4A, 0x70)
#define C_SEL     RGBA(0x4C, 0xD9, 0x64, 0x80)
#define C_HINT    RGBA(0x3A, 0x9B, 0xF0, 0x88)
#define C_CHECK   RGBA(0xF0, 0x3C, 0x3C, 0xA0)
#define C_DOT     RGBA(0x20, 0x30, 0x40, 0x55)
#define C_CURSOR  RGBA(0x35, 0xA6, 0xF2, 0xFF)

/* ------------------------------------------------------------ layout */
#define BX 34
#define BY 16
#define BS 48
#define PX 432            /* side panel */
#define PY 50
#define PW 196
#define PH 358
#define LIST_ROWS 8
#define MOVE_ROWS 8
#define MOVE_Y (PY + 102)
#define MOVE_RH 18

/* --------------------------------------------------------------- input */
enum { IN_A = 1, IN_B = 2, IN_UP = 4, IN_DOWN = 8, IN_LEFT = 16, IN_RIGHT = 32,
       IN_PLUS = 64, IN_MINUS = 128, IN_1 = 256, IN_2 = 512, IN_HOME = 1024 };

static u32 in_down;
static int ptr_valid, ptr_x, ptr_y;
static float ptr_fx, ptr_fy, ptr_ang;
static volatile int want_exit;
static int sd_ok;
static u32 frame_no;

static void on_reset(u32 irq, void *ctx) { (void)irq; (void)ctx; want_exit = 1; }
static void on_power(void) { want_exit = 1; }

static void poll_input(void)
{
    WPAD_ScanPads();
    PAD_ScanPads();
    u32 w = WPAD_ButtonsDown(0), p = PAD_ButtonsDown(0);
    in_down = 0;
    if (w & WPAD_BUTTON_A) in_down |= IN_A;
    if (w & WPAD_BUTTON_B) in_down |= IN_B;
    if (w & WPAD_BUTTON_UP) in_down |= IN_UP;
    if (w & WPAD_BUTTON_DOWN) in_down |= IN_DOWN;
    if (w & WPAD_BUTTON_LEFT) in_down |= IN_LEFT;
    if (w & WPAD_BUTTON_RIGHT) in_down |= IN_RIGHT;
    if (w & WPAD_BUTTON_PLUS) in_down |= IN_PLUS;
    if (w & WPAD_BUTTON_MINUS) in_down |= IN_MINUS;
    if (w & WPAD_BUTTON_1) in_down |= IN_1;
    if (w & WPAD_BUTTON_2) in_down |= IN_2;
    if (w & WPAD_BUTTON_HOME) in_down |= IN_HOME;
    if (p & PAD_BUTTON_A) in_down |= IN_A;
    if (p & PAD_BUTTON_B) in_down |= IN_B;
    if (p & PAD_BUTTON_UP) in_down |= IN_UP;
    if (p & PAD_BUTTON_DOWN) in_down |= IN_DOWN;
    if (p & PAD_BUTTON_LEFT) in_down |= IN_LEFT;
    if (p & PAD_BUTTON_RIGHT) in_down |= IN_RIGHT;
    if (p & PAD_TRIGGER_R) in_down |= IN_PLUS;
    if (p & PAD_TRIGGER_L) in_down |= IN_MINUS;
    if (p & PAD_BUTTON_X) in_down |= IN_1;
    if (p & PAD_BUTTON_Y) in_down |= IN_2;
    if (p & PAD_BUTTON_START) in_down |= IN_HOME;

    ir_t ir;
    WPAD_IR(0, &ir);
    if (ir.valid) {                                   /* light smoothing: the IR camera is jittery */
        if (!ptr_valid) { ptr_fx = ir.x; ptr_fy = ir.y; }
        else if (fabsf(ir.x - ptr_fx) + fabsf(ir.y - ptr_fy) > 14.0f) { ptr_fx = ir.x; ptr_fy = ir.y; }   /* real movement: follow exactly */
        else { ptr_fx += (ir.x - ptr_fx) * 0.5f; ptr_fy += (ir.y - ptr_fy) * 0.5f; }
        ptr_ang = ir.angle;
        ptr_x = (int)ptr_fx; ptr_y = (int)ptr_fy;
    }
    ptr_valid = ir.valid;
}

/* ---------------------------------------------------------------- game */
typedef struct {
    Pos      pos;
    Move     line[MAX_GAME];
    char     san[MAX_GAME][10];
    int      total;
    char     start_fen[100];
    PgnTags  tags;
} Game;

static Game *G;

static void game_reset(Game *g, const char *fen)
{
    if (!fen || !*fen || !pos_set_fen(&g->pos, fen)) { pos_startpos(&g->pos); fen = ""; }
    strncpy(g->start_fen, fen, sizeof g->start_fen - 1);
    g->start_fen[sizeof g->start_fen - 1] = 0;
    g->total = 0;
}

static void game_push(Game *g, Move m)
{
    if (g->total >= MAX_GAME - 1) return;
    move_to_san(&g->pos, m, g->san[g->total], 1);
    g->line[g->total++] = m;
    make_move(&g->pos, m);
}

static void game_goto(Game *g, int n)
{
    if (n < 0) n = 0;
    if (n > g->total) n = g->total;
    while (g->pos.nply > n) unmake_move(&g->pos, g->line[g->pos.nply - 1]);
    while (g->pos.nply < n) make_move(&g->pos, g->line[g->pos.nply]);
}

/* ------------------------------------------------------- engine thread */
typedef struct {
    Pos         *pos;
    Limits       lim;
    volatile Info info;
    volatile int  running, done;
    Move          result;
    lwp_t         thread;
    void         *stack;
} Think;
static Think T;
#define THINK_STACK (256 * 1024)

static void *think_main(void *arg)
{
    (void)arg;
    T.result = eng_search(T.pos, &T.lim, &T.info);
    T.done = 1;
    return NULL;
}

static void think_start(const Pos *src, int depth, u32 ms)
{
    if (T.running) return;
    if (!T.pos) T.pos = (Pos *)memalign(32, sizeof(Pos));
    memcpy(T.pos, src, sizeof(Pos));
    T.lim.max_depth = depth; T.lim.time_ms = ms;
    T.done = 0; T.running = 1; T.result = NOMOVE;
    T.stack = memalign(32, THINK_STACK);
    eng_stop = 0;
    LWP_CreateThread(&T.thread, think_main, NULL, T.stack, THINK_STACK, 64);
}

static int think_finished(void)
{
    if (!T.running || !T.done) return 0;
    void *ret;
    LWP_JoinThread(T.thread, &ret);
    free(T.stack); T.stack = NULL;
    T.running = 0;
    return 1;
}

static void think_cancel(void)
{
    if (!T.running) return;
    eng_stop = 1;
    void *ret;
    LWP_JoinThread(T.thread, &ret);
    free(T.stack); T.stack = NULL;
    T.running = 0; T.done = 0;
}

/* --------------------------------------------------------------- state */
typedef enum { S_MENU, S_PLAY, S_FILES, S_GAMES, S_REVIEW, S_LOBBY, S_KEYPAD, S_WAIT } Screen;
static Screen screen = S_MENU;

static const struct { int depth; u32 ms; const char *name; } LEVELS[] = {
    { 1, 0, "Beginner" }, { 2, 0, "Casual" }, { 4, 400, "Club" },
    { 12, 1500, "Strong" }, { 20, 4000, "Max (4s)" }, { 30, 10000, "Max (10s)" },
};
#define N_LEVELS 6
static int level = 3;

static int human = WHITE, flipped = 0;
static int cur_sq = 4;           /* 0x88 square under the cursor */
static int sel_sq = -1;
static Move legal[MAX_MOVES]; static int legal_n;
static GameStatus status;
static int promo_from = -1, promo_to = -1;      /* pending promotion */
static int analysing;                           /* current think is analysis, not a move */
static int hint_from = -1, hint_to = -1;
static char pv_text[96], eval_text[24], open_text[96], msg[96];
static int  eval_valid; static uint64_t eval_key; static int eval_cp_white;
static int  foc;                                /* keyboard / D-pad focus on menu-like screens */

/* online play */
static int  online;                             /* the current S_PLAY game is against a person over the network */
static int  online_over;                        /* ... and it has ended for a non-chess reason */
static char online_msg[64], opp_name[32], my_name[24];
static int  opp_draw, my_draw, resign_arm;
static char srv_host[64] = "127.0.0.1"; static int srv_port = 7777;
static char room_code[16];                      /* "" = quick match */
static int  wait_phase;                         /* 0 connecting, 1 waiting for opponent, 2 failed */
static char wait_err[96];
static int  join_sent;                          /* HELLO/JOIN already sent on this connection */

/* keypad */
enum { KP_ADDR, KP_ROOM };
static int kp_mode; static char kp_buf[80]; static Screen kp_return = S_MENU;

/* file browser / PGN data */
#define MAX_FILES 64
#define MAX_GAMES 2000
#define PGN_CAP (3 * 1024 * 1024)
static char  file_names[MAX_FILES][96]; static int n_files, file_sel, file_scroll;
static char *pgn_buf; static size_t pgn_len; static int pgn_owned;
static size_t *pgn_off; static int pgn_n, game_sel, game_scroll;

static void fmt_score(int cp_white, int mate_ok, char *out)
{
    if (mate_ok && IS_MATE_SCORE(cp_white)) {
        int plies = MATE_SCORE - (cp_white > 0 ? cp_white : -cp_white);
        sprintf(out, "%sM%d", cp_white > 0 ? "+" : "-", (plies + 1) / 2);
    } else sprintf(out, "%+.2f", cp_white / 100.0f);
}

static void refresh(void)
{
    legal_n = gen_legal(&G->pos, legal);
    status = game_status(&G->pos);
    sel_sq = -1; hint_from = hint_to = -1; pv_text[0] = 0;
    eval_valid = (eval_key == G->pos.key) ? eval_valid : 0;
    /* latest named opening along the line */
    open_text[0] = 0;
    Pos *p = &G->pos;
    int keep = p->nply;
    for (int i = keep; i >= 0; i--) {
        const char *o = openings_lookup(p->key);
        if (o) { strncpy(open_text, o, sizeof open_text - 1); open_text[sizeof open_text - 1] = 0; break; }
        if (i == 0) break;
        unmake_move(p, G->line[i - 1]);
    }
    while (p->nply < keep) make_move(p, G->line[p->nply]);
}

static int game_over_now(void) { return status != ST_PLAYING || online_over; }

static void status_message(void)
{
    msg[0] = 0;
    int stm = G->pos.side;
    switch (status) {
    case ST_CHECKMATE: sprintf(msg, "Checkmate - %s wins", stm == WHITE ? "Black" : "White"); break;
    case ST_STALEMATE: strcpy(msg, "Draw by stalemate"); break;
    case ST_FIFTY: strcpy(msg, "Draw - fifty-move rule"); break;
    case ST_REPETITION: strcpy(msg, "Draw by repetition"); break;
    case ST_MATERIAL: strcpy(msg, "Draw - insufficient material"); break;
    default:
        if (online_over) strcpy(msg, online_msg);
        else if (screen == S_PLAY && online) {
            if (opp_draw) strcpy(msg, "Opponent offers a draw");
            else if (stm == human) strcpy(msg, in_check(&G->pos) ? "Check! Your move" : "Your move");
            else snprintf(msg, sizeof msg, "Waiting for %s...", opp_name);
        }
        else if (screen == S_PLAY) strcpy(msg, T.running && !analysing ? "Engine is thinking..." : stm == human ? (in_check(&G->pos) ? "Check! Your move" : "Your move") : "Engine to move");
        else strcpy(msg, stm == WHITE ? "White to move" : "Black to move");
    }
}

static void start_game(int side)
{
    think_cancel();
    online = 0; online_over = 0; nc_close();
    human = side; flipped = (side == BLACK);
    game_reset(G, NULL);
    eng_new_game();
    memset(&G->tags, 0, sizeof G->tags);
    eval_valid = 0; eval_key = 0; analysing = 0; promo_from = -1;
    cur_sq = side == WHITE ? SQ(4, 1) : SQ(4, 6);
    screen = S_PLAY;
    refresh();
}

static void start_online_game(int side, const char *opp)
{
    think_cancel();
    online = 1; online_over = 0; online_msg[0] = 0; opp_draw = my_draw = resign_arm = 0;
    snprintf(opp_name, sizeof opp_name, "%s", opp);
    human = side; flipped = (side == BLACK);
    game_reset(G, NULL);
    eng_new_game();
    memset(&G->tags, 0, sizeof G->tags);
    eval_valid = 0; eval_key = 0; analysing = 0; promo_from = -1;
    cur_sq = side == WHITE ? SQ(4, 1) : SQ(4, 6);
    screen = S_PLAY;
    refresh();
}

static void engine_move_now(void)
{
    if (online || status != ST_PLAYING || G->pos.side == human || T.running) return;
    analysing = 0;
    think_start(&G->pos, LEVELS[level].depth, LEVELS[level].ms ? LEVELS[level].ms : 0);
}

static void play_move(Move m)
{
    if (online) {                                    /* tell the other side before anything else */
        char u[8], l[24]; move_to_uci(m, u); snprintf(l, sizeof l, "MOVE %s", u); nc_send(l);
        my_draw = 0; opp_draw = 0; resign_arm = 0;
    }
    game_push(G, m);
    refresh();
    eval_valid = 0;
    if (screen == S_PLAY) engine_move_now();
}

static void start_analysis(void)
{
    if (online) return;                              /* no engine help in a game against a person */
    if (T.running) { think_cancel(); analysing = 0; return; }
    if (status != ST_PLAYING) return;
    analysing = 1;
    think_start(&G->pos, 24, 3000);
}

static void finish_think(void)
{
    if (!think_finished()) return;
    Info inf; memcpy(&inf, (const void *)&T.info, sizeof inf);
    int white_cp = G->pos.side == WHITE ? inf.score : -inf.score;
    if (analysing) {
        analysing = 0;
        if (inf.best != NOMOVE) {
            hint_from = M_FROM(inf.best); hint_to = M_TO(inf.best);
            eval_valid = 1; eval_key = G->pos.key; eval_cp_white = white_cp;
            fmt_score(white_cp, 1, eval_text);
            /* PV in SAN on the live position */
            char *o = pv_text; int made = 0;
            for (int i = 0; i < inf.pvlen && i < 8; i++) {
                char s[12];
                move_to_san(&G->pos, inf.pv[i], s, 1);
                if (!make_move(&G->pos, inf.pv[i])) break;
                made++;
                o += sprintf(o, "%s ", s);
                if (o - pv_text > 80) break;
            }
            while (made--) unmake_move(&G->pos, G->pos.st[G->pos.nply - 1].move);
        }
        return;
    }
    if (T.result != NOMOVE && screen == S_PLAY && G->pos.side != human) {
        eval_valid = 1; eval_key = 0; eval_cp_white = white_cp; /* shown until next move */
        fmt_score(white_cp, 1, eval_text);
        sprintf(pv_text, "depth %d  %llu kn", inf.depth, (unsigned long long)(inf.nodes / 1000));
        Move m = T.result;
        game_push(G, m);
        refresh();
        eval_valid = 1;
    }
}

/* -------------------------------------------------------------- files */
static const char *PGN_DIRS[] = { "sd:/apps/wii-croissant/pgn", "usb:/apps/wii-croissant/pgn",
                                  "sd:/pgn", "usb:/pgn", "sd:/apps/wii-croissant", "usb:/apps/wii-croissant" };
static char file_dirs[MAX_FILES][4];  /* index into PGN_DIRS stored as text digit */

static void scan_files(void)
{
    n_files = 0;
    strcpy(file_names[n_files], "[ Built-in sample games ]"); file_dirs[n_files][0] = 'S'; n_files++;
    for (int d = 0; d < (int)(sizeof PGN_DIRS / sizeof *PGN_DIRS); d++) {
        DIR *dir = opendir(PGN_DIRS[d]);
        if (!dir) continue;
        struct dirent *e;
        while ((e = readdir(dir)) && n_files < MAX_FILES) {
            size_t l = strlen(e->d_name);
            if (l < 5 || strcasecmp(e->d_name + l - 4, ".pgn")) continue;
            snprintf(file_names[n_files], sizeof file_names[0], "%s", e->d_name);
            file_dirs[n_files][0] = '0' + d; file_dirs[n_files][1] = 0;
            n_files++;
        }
        closedir(dir);
    }
    file_sel = file_scroll = 0;
}

static void free_pgn(void)
{
    if (pgn_owned) free(pgn_buf);
    pgn_buf = NULL; pgn_owned = 0; pgn_len = 0; pgn_n = 0;
}

static int open_file(int idx)
{
    free_pgn();
    if (!pgn_off) pgn_off = (size_t *)malloc(sizeof(size_t) * MAX_GAMES);
    if (file_dirs[idx][0] == 'S') {
        pgn_buf = (char *)sample_bin; pgn_len = sample_bin_size; pgn_owned = 0;
    } else {
        char path[256];
        snprintf(path, sizeof path, "%s/%s", PGN_DIRS[file_dirs[idx][0] - '0'], file_names[idx]);
        FILE *f = fopen(path, "rb");
        if (!f) return 0;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz > PGN_CAP) sz = PGN_CAP;
        pgn_buf = (char *)malloc((size_t)sz + 1);
        if (!pgn_buf) { fclose(f); return 0; }
        pgn_len = fread(pgn_buf, 1, (size_t)sz, f);
        pgn_buf[pgn_len] = 0; pgn_owned = 1;
        fclose(f);
    }
    pgn_n = pgn_index(pgn_buf, pgn_len, pgn_off, MAX_GAMES);
    game_sel = game_scroll = 0;
    return pgn_n > 0;
}

static void open_game(int gi)
{
    think_cancel();
    online = 0; online_over = 0;
    size_t end = gi + 1 < pgn_n ? pgn_off[gi + 1] : pgn_len;
    G->total = pgn_parse(pgn_buf, pgn_off[gi], end, &G->tags, G->line, MAX_GAME - 1, &G->pos);
    game_reset(G, G->tags.fen);
    int n = G->total;
    Move tmp[MAX_GAME]; memcpy(tmp, G->line, sizeof(Move) * n);
    G->total = 0;
    for (int i = 0; i < n; i++) game_push(G, tmp[i]);
    game_goto(G, 0);
    flipped = 0; analysing = 0; eval_valid = 0; eval_key = 0;
    screen = S_REVIEW;
    refresh();
}

/* -------------------------------------------------- server address (SD) */
static const char *CFG_PATHS[] = { "sd:/apps/wii-croissant/server.txt", "usb:/apps/wii-croissant/server.txt" };

static void parse_server(const char *s)
{
    char h[64]; int p = srv_port;
    const char *c = strchr(s, ':');
    size_t n = c ? (size_t)(c - s) : strlen(s);
    if (n == 0 || n >= sizeof h) return;
    memcpy(h, s, n); h[n] = 0;
    if (c && atoi(c + 1) > 0 && atoi(c + 1) < 65536) p = atoi(c + 1);
    strcpy(srv_host, h); srv_port = p;
}

static void load_server(void)
{
    const char *e = getenv("WC_SERVER");                 /* PC test harness */
    if (e && *e) { parse_server(e); return; }
    for (unsigned i = 0; i < sizeof CFG_PATHS / sizeof *CFG_PATHS; i++) {
        FILE *f = fopen(CFG_PATHS[i], "r");
        if (!f) continue;
        char line[96] = "";
        if (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n ")] = 0; parse_server(line); }
        fclose(f);
        return;
    }
}

static void save_server(void)
{
    for (unsigned i = 0; i < sizeof CFG_PATHS / sizeof *CFG_PATHS; i++) {
        FILE *f = fopen(CFG_PATHS[i], "w");
        if (!f) continue;
        fprintf(f, "%s:%d\n", srv_host, srv_port);
        fclose(f);
        return;
    }
}

/* ------------------------------------------------------------ UI helpers */
static int hit(int px, int py, int x, int y, int w, int h) { return px >= x && px < x + w && py >= y && py < y + h; }
static int over(float x, float y, float w, float h) { return ptr_valid && hit(ptr_x, ptr_y, (int)x, (int)y, (int)w, (int)h); }
static int clicked(float x, float y, float w, float h) { return (in_down & IN_A) && over(x, y, w, h); }

static void text_fit(float x, float y, float scale, u32 col, const char *s, float maxw)
{
    char buf[128]; snprintf(buf, sizeof buf, "%s", s);
    if (gfx_text_w(buf, scale) > maxw) {
        int n = (int)strlen(buf);
        while (n > 1 && gfx_text_w(buf, scale) + gfx_text_w("...", scale) > maxw) buf[--n] = 0;
        strcat(buf, "...");
    }
    gfx_text(x, y, scale, col, buf);
}

static int wrap_text(float x, float y, float scale, u32 col, const char *s, float maxw, int maxlines, float lh)
{
    int lines = 0; char line[96];
    while (*s && lines < maxlines) {
        int n = 0, last = -1;
        while (s[n] && n < (int)sizeof line - 1) {
            line[n] = s[n]; line[n + 1] = 0;
            if (gfx_text_w(line, scale) > maxw) break;
            if (s[n] == ' ') last = n;
            n++;
        }
        if (s[n] && last > 0) n = last;                  /* break at the last space that fitted */
        else if (s[n] && n == 0) n = 1;
        memcpy(line, s, n); line[n] = 0;
        gfx_text(x, y + lines * lh, scale, col, line);
        s += n; while (*s == ' ') s++;
        lines++;
    }
    return lines;
}

/* The Wii Menu "pill" button.  Returns 1 when clicked. */
static int pill(float x, float y, float w, float h, const char *label, int enabled, float scale)
{
    int hov = enabled && over(x, y, w, h);
    gfx_nine(SPR_PILL, x, y, w, h, enabled ? C_WHITE : RGBA(255, 255, 255, 0xA0));
    if (hov) gfx_nine(SPR_PILL_HI, x - 12, y - 12, w + 24, h + 24, C_WHITE);
    gfx_text_c(x + w / 2, y + h / 2 - GFX_CAP(scale) / 2, scale, enabled ? C_INK : C_DIM, label);
    return hov && (in_down & IN_A);
}

static void card(float x, float y, float w, float h)
{
    gfx_nine(SPR_SHADOW, x - 12, y - 8, w + 24, h + 24, C_WHITE);
    gfx_nine(SPR_CARD, x, y, w, h, C_WHITE);
}

static void screen_title(const char *title, const char *sub)
{
    gfx_text(30, 20, 1.5f, C_INK, title);
    if (sub) gfx_text(31, 52, 0.8f, C_DIM, sub);
}

static void bottom_bar(const char *left)
{
    gfx_bar(1, SCREEN_H - BARSM_H);
    if (left) gfx_text(24, SCREEN_H - 30, 0.8f, C_DIM, left);
}

static void draw_pointer(void)
{
    if (!ptr_valid) return;
    gfx_sprite_rot(SPR_POINTER, (float)ptr_x, (float)ptr_y, POINTER_HX, POINTER_HY, ptr_ang, C_WHITE);
}

static int pointer_to_square_flip(void)
{
    if (!ptr_valid || !hit(ptr_x, ptr_y, BX, BY, BS * 8, BS * 8)) return -1;
    int f = (ptr_x - BX) / BS, r = (ptr_y - BY) / BS;
    if (flipped) f = 7 - f; else r = 7 - r;
    return SQ(f, r);
}

static inline int sq_x(int f) { return BX + (flipped ? 7 - f : f) * BS; }
static inline int sq_y(int r) { return BY + (flipped ? r : 7 - r) * BS; }

/* ------------------------------------------------------------- board */
static void draw_board(void)
{
    card(BX - 8, BY - 8, BS * 8 + 16, BS * 8 + 16);
    int last_from = -1, last_to = -1;
    if (G->pos.nply > 0) { Move lm = G->pos.st[G->pos.nply - 1].move; last_from = M_FROM(lm); last_to = M_TO(lm); }
    int chk_sq = in_check(&G->pos) ? G->pos.kingsq[G->pos.side] : -1;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int s = SQ(f, r), x = sq_x(f), y = sq_y(r);
        int light = (f + r) & 1;
        gfx_rect(x, y, BS, BS, light ? C_SQ_L : C_SQ_D);
        if (s == last_from || s == last_to) gfx_rect(x, y, BS, BS, C_LAST);
        if (s == hint_from || s == hint_to) gfx_rect(x, y, BS, BS, C_HINT);
        if (s == chk_sq) gfx_rect(x, y, BS, BS, C_CHECK);
        if (s == sel_sq) gfx_rect(x, y, BS, BS, C_SEL);
        if ((flipped ? f == 7 : f == 0)) { char c[2] = { (char)('1' + r), 0 }; gfx_text(x + 3, y + 3, 0.62f, light ? C_SQ_D : C_SQ_L, c); }
        if ((flipped ? r == 7 : r == 0)) { char c[2] = { (char)('a' + f), 0 }; gfx_text(x + BS - 10, y + BS - 12, 0.62f, light ? C_SQ_D : C_SQ_L, c); }
    }
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int pc = G->pos.sq[SQ(f, r)];
        if (pc) gfx_piece(pc, sq_x(f) + 1, sq_y(r) + 1, BS - 2, C_WHITE);
    }
    if (sel_sq >= 0) for (int i = 0; i < legal_n; i++) if (M_FROM(legal[i]) == sel_sq) {
        int t = M_TO(legal[i]);
        gfx_sprite(SPR_DOT, sq_x(FILE_OF(t)) + BS / 2 - 7, sq_y(RANK_OF(t)) + BS / 2 - 7, 14, 14, C_DOT);
    }
    /* cursor frame */
    if (!game_over_now() || screen == S_REVIEW) {
        int cx = sq_x(FILE_OF(cur_sq)), cy = sq_y(RANK_OF(cur_sq));
        gfx_rect(cx, cy, BS, 3, C_CURSOR); gfx_rect(cx, cy + BS - 3, BS, 3, C_CURSOR);
        gfx_rect(cx, cy, 3, BS, C_CURSOR); gfx_rect(cx + BS - 3, cy, 3, BS, C_CURSOR);
    }
}

static void draw_eval_bar(void)
{
    float x = 12, y = BY, w = 10, h = BS * 8;
    gfx_rect(x - 1, y - 1, w + 2, h + 2, RGBA(0xA9, 0xAE, 0xB3, 0xFF));
    gfx_rect(x, y, w, h, RGBA(0x45, 0x49, 0x4E, 0xFF));
    if (!eval_valid) { gfx_rect(x, y + h / 2 - 1, w, 2, RGBA(0x90, 0x95, 0x9A, 0xFF)); return; }
    float p = 0.5f + 0.5f * tanhf(eval_cp_white / 350.0f);
    float wh = h * p;
    if (!flipped) gfx_rect(x, y + h - wh, w, wh, C_WHITE); else gfx_rect(x, y, w, wh, C_WHITE);
}

static void draw_player(float x, float y, int color, const char *name, int active, u32 col)
{
    if (active) gfx_sprite(SPR_DOT, x - 3, y - 3, 22, 22, RGBA(0x35, 0xA6, 0xF2, 0x90));
    gfx_sprite(SPR_DOT, x, y, 16, 16, RGBA(0x98, 0x9E, 0xA4, 0xFF));
    gfx_sprite(SPR_DOT, x + 2, y + 2, 12, 12, color == WHITE ? C_WHITE : RGBA(0x26, 0x28, 0x2C, 0xFF));
    text_fit(x + 26, y + 1, 0.95f, col, name, PW - 56);
}

static int move_first_row(void)
{
    int total_rows = (G->total + 1) / 2, cur_ply = G->pos.nply, cur_row = cur_ply > 0 ? (cur_ply - 1) / 2 : 0;
    int first = cur_row - MOVE_ROWS + 3; if (first > total_rows - MOVE_ROWS) first = total_rows - MOVE_ROWS; if (first < 0) first = 0;
    return first;
}

static void draw_panel(void)
{
    card(PX, PY, PW, PH);
    char buf[96];
    const float x0 = PX + 14;
    int stm = G->pos.side;
    if (screen == S_PLAY) {
        sprintf(buf, "You");
        char opp[64]; if (online) snprintf(opp, sizeof opp, "%s", opp_name); else sprintf(opp, "Engine  L%d", level + 1);
        draw_player(x0, PY + 12, human, buf, stm == human && !game_over_now(), C_INK_D);
        draw_player(x0, PY + 38, 1 - human, opp, stm != human && !game_over_now(), C_INK);
    } else {
        draw_player(x0, PY + 12, WHITE, G->tags.white[0] ? G->tags.white : "White", stm == WHITE, C_INK_D);
        draw_player(x0, PY + 38, BLACK, G->tags.black[0] ? G->tags.black : "Black", stm == BLACK, C_INK);
    }
    if (open_text[0]) wrap_text(x0, PY + 68, 0.72f, C_BLUE, open_text, PW - 28, 2, 15);
    gfx_rect(PX + 12, MOVE_Y - 6, PW - 24, 1, RGBA(0xD5, 0xD9, 0xDD, 0xFF));

    /* move list */
    int cur_ply = G->pos.nply, total_rows = (G->total + 1) / 2, first = move_first_row();
    for (int i = 0; i < MOVE_ROWS && first + i < total_rows; i++) {
        int mv = first + i; float y = MOVE_Y + i * MOVE_RH;
        sprintf(buf, "%d.", mv + 1);
        gfx_text(x0, y + 2, 0.78f, C_DIM, buf);
        for (int k = 0; k < 2; k++) {
            int ply = mv * 2 + k;
            if (ply >= G->total) break;
            float x = PX + 52 + k * 70;
            int hov = screen == S_REVIEW && over(x - 4, y, 68, MOVE_RH);
            if (ply == cur_ply - 1) gfx_nine(SPR_WHITE_RR, x - 4, y, 64, MOVE_RH - 1, RGBA(0x35, 0xA6, 0xF2, 0xFF));
            else if (hov) gfx_nine(SPR_WHITE_RR, x - 4, y, 64, MOVE_RH - 1, RGBA(0xDD, 0xEC, 0xF8, 0xFF));
            gfx_text(x, y + 2, 0.82f, ply == cur_ply - 1 ? C_WHITE : C_INK_D, G->san[ply]);
        }
    }
    /* eval + pv */
    float ey = MOVE_Y + MOVE_ROWS * MOVE_RH + 6;
    gfx_rect(PX + 12, ey - 4, PW - 24, 1, RGBA(0xD5, 0xD9, 0xDD, 0xFF));
    if (T.running) {
        Info inf; memcpy(&inf, (const void *)&T.info, sizeof inf);
        const char *spin = "|/-\\";
        sprintf(buf, "%c  depth %d", spin[(frame_no / 8) & 3], inf.depth);
        gfx_text(x0, ey + 2, 0.85f, C_BLUE, buf);
        if (inf.depth) { int wcp = G->pos.side == WHITE ? inf.score : -inf.score; char sc[16]; fmt_score(wcp, 1, sc); sprintf(buf, "%s   %llu kn", sc, (unsigned long long)(inf.nodes / 1000)); gfx_text(x0, ey + 20, 0.75f, C_DIM, buf); }
    } else if (eval_valid) {
        sprintf(buf, "Eval %s", eval_text);
        gfx_text(x0, ey + 2, 0.85f, C_INK_D, buf);
        if (pv_text[0]) wrap_text(x0, ey + 20, 0.68f, C_DIM, pv_text, PW - 28, 2, 14);
    }
}

static void draw_status(void)
{
    status_message();
    gfx_bar(1, SCREEN_H - BARSM_H);
    gfx_text(BX, SCREEN_H - 43, 1.0f, game_over_now() ? C_BLUE : C_INK_D, msg);
    const char *help = screen == S_PLAY ? (online ? "A move   B cancel   2 flip   HOME menu"
                                                  : "A move   B cancel   - undo   1 hint   2 flip   HOME menu")
                                        : "< > step   ^ v ends   + / - game   1 analyse   2 flip   B back";
    gfx_text(BX, SCREEN_H - 20, 0.66f, C_DIM, help);
}

static const Move PROMO_ORDER[4] = { QUEEN, ROOK, BISHOP, KNIGHT };
static void draw_promo(void)
{
    if (promo_from < 0) return;
    gfx_rect(0, 0, SCREEN_W, SCREEN_H, RGBA(0x20, 0x28, 0x30, 0x90));
    card(BX + 2 * BS - 14, BY + 3 * BS - 40, 4 * BS + 28, BS + 56);
    gfx_text_c(BX + 4 * BS, BY + 3 * BS - 26, 0.9f, C_INK, "Promote to");
    for (int i = 0; i < 4; i++) {
        int pc = (int)PROMO_ORDER[i] | (G->pos.side << 3);
        int x = BX + (2 + i) * BS, y = BY + 3 * BS;
        gfx_rect(x, y, BS, BS, (i & 1) ? C_SQ_L : C_SQ_D);
        if (over(x, y, BS, BS)) gfx_rect(x, y, BS, BS, C_HINT);
        gfx_piece(pc, x + 1, y + 1, BS - 2, C_WHITE);
    }
}

/* ------------------------------------------------- main menu (Wii Menu) */
#define TILE_X0 29
#define TILE_Y0 40
#define TILE_W 138
#define TILE_H 91
#define TILE_G 10
#define MENU_COLS 4
#define MENU_ROWS 3
#define FOC_WII 12
#define FOC_MAIL 13
enum { A_WHITE, A_BLACK, A_ONLINE, A_REVIEW, A_LEVEL, A_SERVER, A_EXIT, A_NONE };
static const int MENU_ACT[12] = { A_WHITE, A_BLACK, A_ONLINE, A_REVIEW, A_LEVEL, A_SERVER, A_EXIT, A_NONE, A_NONE, A_NONE, A_NONE, A_NONE };

static float tile_x(int c) { return TILE_X0 + c * (TILE_W + TILE_G); }
static float tile_y(int r) { return TILE_Y0 + r * (TILE_H + TILE_G); }

static void menu_tile(int idx, int p1, int p2, const char *l1, const char *l2, int focused)
{
    float x = tile_x(idx % MENU_COLS), y = tile_y(idx / MENU_COLS);
    gfx_nine(SPR_TILE, x, y, TILE_W, TILE_H, C_WHITE);
    float tx;
    if (p2) { gfx_piece(p1, x + 3, y + 18, 46, C_WHITE); gfx_piece(p2, x + 25, y + 26, 46, C_WHITE); tx = x + 76; }
    else { if (p1) gfx_piece(p1, x + 6, y + 18, 54, C_WHITE); tx = x + 66; }
    float avail = x + TILE_W - 8 - tx, sc = 1.05f;
    while (sc > 0.62f && gfx_text_w(l2, sc) > avail) sc -= 0.04f;
    gfx_text(tx, y + 25, 0.74f, C_DIM, l1);
    gfx_text(tx, y + 44, sc, C_INK_D, l2);
    if (focused) gfx_nine(SPR_TILE_HI, x - 14, y - 14, TILE_W + 28, TILE_H + 28, C_WHITE);
}

static void draw_clock(void)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    static const char *DAYS[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    char hm[16], ap[4], date[24];
    int h = tm ? tm->tm_hour : 9, m = tm ? tm->tm_min : 0;
    snprintf(hm, sizeof hm, "%d:%02d", h % 12 == 0 ? 12 : h % 12, m);
    strcpy(ap, h >= 12 ? "PM" : "AM");
    snprintf(date, sizeof date, "%s %d/%d", tm ? DAYS[tm->tm_wday] : "Sun", tm ? tm->tm_mon + 1 : 1, tm ? tm->tm_mday : 1);
    float w = gfx_text_w(hm, 2.3f), cx = SCREEN_W / 2.0f;
    float x = cx - (w + 38) / 2;
    gfx_text(x, 359, 2.3f, RGBA(0x80, 0x84, 0x88, 0xFF), hm);
    gfx_text(x + w + 8, 376, 0.8f, RGBA(0x80, 0x84, 0x88, 0xFF), ap);
    gfx_text_c(cx, 413, 1.25f, RGBA(0x7A, 0x7E, 0x83, 0xFF), date);
}

static void menu_do(int act)
{
    switch (act) {
    case A_WHITE: start_game(WHITE); break;
    case A_BLACK: start_game(BLACK); break;
    case A_ONLINE: wait_err[0] = 0; foc = 0; screen = S_LOBBY; break;
    case A_REVIEW: scan_files(); screen = S_FILES; break;
    case A_LEVEL: level = (level + 1) % N_LEVELS; break;
    case A_SERVER: kp_mode = KP_ADDR; snprintf(kp_buf, sizeof kp_buf, "%s:%d", srv_host, srv_port); kp_return = S_MENU; foc = 0; screen = S_KEYPAD; break;
    case A_EXIT: want_exit = 1; break;
    }
}

static int menu_focusable(int f) { return f >= FOC_WII || (f >= 0 && f < 12 && MENU_ACT[f] != A_NONE); }

static void screen_menu(void)
{
    /* pointer hover */
    if (ptr_valid) {
        for (int i = 0; i < 12; i++) if (menu_focusable(i) && over(tile_x(i % 4), tile_y(i / 4), TILE_W, TILE_H)) foc = i;
        if (over(22, 392, 68, 64)) foc = FOC_WII;
        if (over(550, 392, 68, 64)) foc = FOC_MAIL;
    }
    /* D-pad */
    int dc = ((in_down & IN_RIGHT) ? 1 : 0) - ((in_down & IN_LEFT) ? 1 : 0);
    int dr = ((in_down & IN_DOWN) ? 1 : 0) - ((in_down & IN_UP) ? 1 : 0);
    if (foc == 4 && dc) level = (level + N_LEVELS + dc) % N_LEVELS;
    else if (foc >= FOC_WII) {
        if (dr < 0) foc = foc == FOC_WII ? 4 : 6;
        else if (dc) foc = foc == FOC_WII ? FOC_MAIL : FOC_WII;
    } else if (dc || dr) {
        int c = foc % 4, r = foc / 4, nf = -1;
        for (int step = 0; step < 4 && nf < 0; step++) {
            c += dc; r += dr;
            if (r > 1) { nf = c < 2 ? FOC_WII : FOC_MAIL; break; }
            if (c < 0 || c > 3 || r < 0) break;
            if (menu_focusable(r * 4 + c)) nf = r * 4 + c;
        }
        if (nf >= 0) foc = nf;
    }
    if (!menu_focusable(foc)) foc = 0;

    gfx_bg();
    /* channel grid */
    for (int i = 0; i < 12; i++) {
        int act = MENU_ACT[i];
        float x = tile_x(i % 4), y = tile_y(i / 4);
        if (act == A_NONE) { gfx_nine(SPR_GHOST, x, y, TILE_W, TILE_H, C_WHITE); continue; }
    }
    char lv[40]; snprintf(lv, sizeof lv, "L%d %s", level + 1, LEVELS[level].name);
    char sv[80]; snprintf(sv, sizeof sv, "%s", srv_host);
    menu_tile(0, WK, 0, "Play as", "White", foc == 0);
    menu_tile(1, BK, 0, "Play as", "Black", foc == 1);
    menu_tile(2, WN, BN, "Play", "Online", foc == 2);
    menu_tile(3, WB, 0, "Review", "PGN", foc == 3);
    menu_tile(4, BQ, 0, "Engine", lv, foc == 4);
    menu_tile(5, WR, 0, "Server", sv, foc == 5);
    menu_tile(6, BP, 0, "Leave", "Exit", foc == 6);
    /* level arrows */
    gfx_sprite(SPR_ARROW_L, tile_x(0) + 6, tile_y(1) + TILE_H - 22, 14, 14, RGBA(0x9A, 0xA0, 0xA6, 0xFF));
    gfx_sprite(SPR_ARROW_R, tile_x(0) + TILE_W - 20, tile_y(1) + TILE_H - 22, 14, 14, RGBA(0x9A, 0xA0, 0xA6, 0xFF));

    /* bottom bar */
    gfx_bar(0, SCREEN_H - BAR_H);
    draw_clock();
    gfx_sprite(SPR_CIRCLE, 24, 392, 64, 64, C_WHITE);
    if (foc == FOC_WII) gfx_sprite(SPR_CIRCLE_HI, 12, 380, 88, 88, C_WHITE);
    gfx_text_c(56, 424 - GFX_CAP(1.2f) / 2, 1.2f, RGBA(0xB4, 0xB8, 0xBC, 0xFF), "Wii");
    gfx_sprite(SPR_CIRCLE, 552, 392, 64, 64, C_WHITE);
    if (foc == FOC_MAIL) gfx_sprite(SPR_CIRCLE_HI, 540, 380, 88, 88, C_WHITE);
    gfx_sprite(SPR_ENVELOPE, 560, 407, 48, 34, C_WHITE);
    if (sd_ok) gfx_sprite(SPR_SD, 112, 410, 30, 38, C_WHITE);
    gfx_text_c(SCREEN_W / 2.0f, 448, 0.66f, C_DIM, "Point and press A   -   D-pad also works   -   HOME to quit");

    if (in_down & IN_A) {
        if (foc < 12) menu_do(MENU_ACT[foc]);
        else if (foc == FOC_WII) want_exit = 1;
        else menu_do(A_ONLINE);
    }
    if (in_down & IN_HOME) want_exit = 1;
}

/* ------------------------------------------------------------ lists */
static void list_nav(int *sel, int *scroll, int n, int rows)
{
    if (in_down & IN_UP) (*sel)--;
    if (in_down & IN_DOWN) (*sel)++;
    if (in_down & IN_LEFT) (*sel) -= rows;
    if (in_down & IN_RIGHT) (*sel) += rows;
    if (*sel < 0) *sel = 0;
    if (*sel >= n) *sel = n - 1;
    if (*sel < *scroll) *scroll = *sel;
    if (*sel >= *scroll + rows) *scroll = *sel - rows + 1;
}

#define ROW_X 30
#define ROW_W 556
#define ROW_Y0 76
#define ROW_PITCH 41
#define ROW_H 36

/* shared list widget: returns 1 if the row `*sel` was activated */
static int list_widget(int *sel, int *scroll, int n, int rows, void (*label)(int, char *, int, char *, int))
{
    int act = 0;
    if (ptr_valid) for (int i = 0; i < rows; i++) if (*scroll + i < n && over(ROW_X, ROW_Y0 + i * ROW_PITCH, ROW_W, ROW_H)) *sel = *scroll + i;
    /* scroll arrows */
    int up = over(598, ROW_Y0, 30, 30), dn = over(598, ROW_Y0 + rows * ROW_PITCH - 40, 30, 30);
    if (up && (in_down & IN_A) && *scroll > 0) { (*scroll)--; if (*sel >= *scroll + rows) *sel = *scroll + rows - 1; }
    if (dn && (in_down & IN_A) && *scroll + rows < n) { (*scroll)++; if (*sel < *scroll) *sel = *scroll; }
    list_nav(sel, scroll, n, rows);
    for (int i = 0; i < rows && *scroll + i < n; i++) {
        int k = *scroll + i; char l[96], r[32];
        label(k, l, sizeof l, r, sizeof r);
        float y = ROW_Y0 + i * ROW_PITCH;
        gfx_nine(SPR_TILE, ROW_X, y, ROW_W, ROW_H, C_WHITE);
        if (k == *sel) gfx_nine(SPR_TILE_HI, ROW_X - 14, y - 14, ROW_W + 28, ROW_H + 28, C_WHITE);
        text_fit(ROW_X + 16, y + 10, 0.95f, C_INK_D, l, ROW_W - 40 - gfx_text_w(r, 0.85f));
        gfx_text(ROW_X + ROW_W - 16 - gfx_text_w(r, 0.85f), y + 11, 0.85f, C_DIM, r);
    }
    gfx_sprite(SPR_CIRCLE, 598, ROW_Y0, 30, 30, *scroll > 0 ? C_WHITE : RGBA(255, 255, 255, 0x70));
    gfx_sprite_rot(SPR_ARROW_R, 613, ROW_Y0 + 15, 8, 8, -90, RGBA(0x80, 0x86, 0x8C, 0xFF));
    gfx_sprite(SPR_CIRCLE, 598, ROW_Y0 + rows * ROW_PITCH - 40, 30, 30, *scroll + rows < n ? C_WHITE : RGBA(255, 255, 255, 0x70));
    gfx_sprite_rot(SPR_ARROW_R, 613, ROW_Y0 + rows * ROW_PITCH - 25, 8, 8, 90, RGBA(0x80, 0x86, 0x8C, 0xFF));
    char cnt[32]; snprintf(cnt, sizeof cnt, "%d / %d", n ? *sel + 1 : 0, n);
    gfx_text(490 - gfx_text_w(cnt, 0.8f), 24, 0.8f, C_DIM, cnt);
    if (in_down & IN_A) act = ptr_valid ? over(ROW_X, ROW_Y0, ROW_W, rows * ROW_PITCH) : 1;
    return act;
}

static void file_label(int k, char *l, int ln, char *r, int rn) { snprintf(l, ln, "%s", file_names[k]); r[0] = 0; (void)rn; }
static void game_label(int k, char *l, int ln, char *r, int rn)
{
    PgnTags t; pgn_tags(pgn_buf, pgn_off[k], k + 1 < pgn_n ? pgn_off[k + 1] : pgn_len, &t);
    snprintf(l, ln, "%d.  %.40s - %.40s", k + 1, t.white, t.black); snprintf(r, rn, "%s", t.result);
}

static void screen_files(void)
{
    gfx_bg();
    screen_title("Choose a PGN file", "SD:/apps/wii-croissant/pgn/*.pgn");
    if (list_widget(&file_sel, &file_scroll, n_files, LIST_ROWS, file_label)) {
        if (open_file(file_sel)) { screen = S_GAMES; msg[0] = 0; }
        else snprintf(msg, sizeof msg, "Could not read that file");
    }
    bottom_bar(NULL);
    if (msg[0]) gfx_text(24, SCREEN_H - 30, 0.9f, C_RED, msg);
    else gfx_text(24, SCREEN_H - 30, 0.8f, C_DIM, "A open   B back");
    int back = pill(502, 10, 126, 34, "Wii Menu", 1, 0.85f);
    if (back || (in_down & (IN_B | IN_HOME))) { msg[0] = 0; screen = S_MENU; foc = 3; }
}

static void screen_games(void)
{
    gfx_bg();
    screen_title("Choose a game", NULL);
    if (list_widget(&game_sel, &game_scroll, pgn_n, LIST_ROWS, game_label)) open_game(game_sel);
    bottom_bar("A open   B back");
    int back = pill(502, 10, 126, 34, "Back", 1, 0.85f);
    if (back || (in_down & (IN_B | IN_HOME))) screen = S_FILES;
}

/* ------------------------------------------------------ online screens */
static void net_leave(void) { nc_close(); online = 0; online_over = 0; }

static void online_connect(const char *room)
{
    snprintf(room_code, sizeof room_code, "%.15s", room);
    wait_phase = 0; wait_err[0] = 0; join_sent = 0;
    nc_open(srv_host, srv_port);
    screen = S_WAIT;
}

static int uci_to_move(const char *u, Move *out)
{
    char s[8];
    for (int i = 0; i < legal_n; i++) { move_to_uci(legal[i], s); if (!strcmp(s, u)) { *out = legal[i]; return 1; } }
    return 0;
}

static void set_over(const char *why) { if (!online_over && status == ST_PLAYING) { online_over = 1; snprintf(online_msg, sizeof online_msg, "%.63s", why); } }

/* Handle everything the server sent.  Used by the waiting screen and by an online game. */
static void net_pump(void)
{
    char ln[128];
    while (nc_recv(ln, sizeof ln)) {
        if (!strncmp(ln, "WAIT", 4)) wait_phase = 1;
        else if (!strncmp(ln, "START ", 6) && screen == S_WAIT) {
            char side[8] = "", name[32] = "Opponent";
            sscanf(ln + 6, "%7s %31s", side, name);
            start_online_game(!strcmp(side, "black") ? BLACK : WHITE, name);
        }
        else if (!strncmp(ln, "MOVE ", 5) && screen == S_PLAY && online) {
            Move m;
            if (G->pos.side != human && !online_over && uci_to_move(ln + 5, &m)) { game_push(G, m); refresh(); opp_draw = my_draw = 0; }
            else { set_over("Out of sync with opponent"); nc_close(); }
        }
        else if (!strcmp(ln, "RESIGN") && screen == S_PLAY) set_over("Opponent resigned - you win");
        else if (!strcmp(ln, "DRAW") && screen == S_PLAY) opp_draw = 1;
        else if (!strcmp(ln, "DRAWN") && screen == S_PLAY) set_over("Draw agreed");
        else if (!strcmp(ln, "LEFT") && screen == S_PLAY) set_over("Opponent left the game");
        else if (!strncmp(ln, "ERR ", 4)) {
            if (screen == S_WAIT) { snprintf(wait_err, sizeof wait_err, "%.95s", ln + 4); wait_phase = 2; nc_close(); }
            else if (screen == S_PLAY) { set_over(ln + 4); }
        }
    }
    NcState st = nc_state();
    if (screen == S_WAIT && wait_phase != 2 && (st == NC_FAILED || st == NC_CLOSED)) {
        snprintf(wait_err, sizeof wait_err, "%s", nc_error()[0] ? nc_error() : "Connection closed"); wait_phase = 2;
    }
    if (screen == S_PLAY && online && !online_over && status == ST_PLAYING && (st == NC_FAILED || st == NC_CLOSED)) set_over("Connection lost");
}

static void net_handshake(void)
{
    if (screen != S_WAIT || wait_phase != 0) { return; }
    if (nc_state() == NC_ONLINE && !join_sent) {
        char l[64];
        snprintf(l, sizeof l, "HELLO %s", my_name); nc_send(l);
        snprintf(l, sizeof l, "JOIN %s", room_code[0] ? room_code : "-"); nc_send(l);
        join_sent = 1;
    }
}

static void screen_lobby(void)
{
    /* focus: 0 quick, 1 private, 2 change server */
    if (ptr_valid) {
        if (over(110, 150, 200, 110)) foc = 0;
        if (over(330, 150, 200, 110)) foc = 1;
        if (over(444, 282, 86, 30)) foc = 2;
    }
    if (in_down & IN_LEFT) foc = foc == 1 ? 0 : foc;
    if (in_down & IN_RIGHT) foc = foc == 0 ? 1 : foc;
    if (in_down & IN_DOWN) foc = 2;
    if (in_down & IN_UP && foc == 2) foc = 0;
    if (foc < 0 || foc > 2) foc = 0;

    gfx_bg();
    screen_title("Play online", "Two Wiis (or a PC) through a Wii Croissant server");
    card(90, 92, 460, 250);
    gfx_text_c(320, 108, 0.95f, C_INK, "How do you want to play?");
    for (int i = 0; i < 2; i++) {
        float x = 110 + i * 220;
        gfx_nine(SPR_TILE, x, 150, 200, 110, C_WHITE);
        if (foc == i) gfx_nine(SPR_TILE_HI, x - 14, 150 - 14, 200 + 28, 110 + 28, C_WHITE);
        if (i == 0) { gfx_piece(WN, x + 10, 170, 56, C_WHITE); gfx_piece(BN, x + 34, 176, 56, C_WHITE); }
        else { gfx_piece(WK, x + 10, 172, 56, C_WHITE); gfx_piece(BQ, x + 36, 176, 56, C_WHITE); }
        gfx_text(x + 98, 172, 0.74f, C_DIM, i == 0 ? "Next in line" : "With a friend");
        gfx_text(x + 98, 192, 1.1f, C_INK_D, i == 0 ? "Quick" : "Private");
        gfx_text(x + 98, 214, 1.1f, C_INK_D, i == 0 ? "match" : "room");
    }
    char sv[96]; snprintf(sv, sizeof sv, "Server  %s:%d", srv_host, srv_port);
    gfx_text(110, 288, 0.9f, C_INK, sv);
    int chg = pill(444, 282, 86, 30, "Change", 1, 0.8f);
    if (wait_err[0]) { text_fit(110, 318, 0.8f, C_RED, wait_err, 420); }
    bottom_bar("A choose   B back");

    int back = pill(502, 10, 126, 34, "Wii Menu", 1, 0.85f);
    if (back || (in_down & (IN_B | IN_HOME))) { screen = S_MENU; foc = 2; return; }
    if (chg || ((in_down & IN_A) && foc == 2 && !ptr_valid)) {
        kp_mode = KP_ADDR; snprintf(kp_buf, sizeof kp_buf, "%s:%d", srv_host, srv_port); kp_return = S_LOBBY; foc = 0; screen = S_KEYPAD; return;
    }
    if (in_down & IN_A) {
        if (foc == 0 && (!ptr_valid || over(110, 150, 200, 110))) { online_connect(""); }
        else if (foc == 1 && (!ptr_valid || over(330, 150, 200, 110))) { kp_mode = KP_ROOM; kp_buf[0] = 0; kp_return = S_LOBBY; foc = 0; screen = S_KEYPAD; }
    }
}

static void screen_wait(void)
{
    net_pump();
    net_handshake();
    if (screen != S_WAIT) return;                       /* the game started */
    gfx_bg();
    screen_title(room_code[0] ? "Private room" : "Quick match", NULL);
    card(110, 120, 420, 190);
    static const char *dots[] = { "", ".", "..", "..." };
    char l[96];
    if (wait_phase == 2) {
        gfx_text_c(320, 150, 1.2f, C_RED, "Could not start the game");
        wrap_text(150, 190, 0.9f, C_INK, wait_err, 340, 3, 22);
    } else {
        if (wait_phase == 0) snprintf(l, sizeof l, "Connecting to %s:%d%s", srv_host, srv_port, dots[(frame_no / 20) & 3]);
        else snprintf(l, sizeof l, "Waiting for an opponent%s", dots[(frame_no / 20) & 3]);
        gfx_text_c(320, 150, 1.2f, C_INK_D, l);
        if (room_code[0]) { snprintf(l, sizeof l, "Room %s - your friend enters the same number", room_code); gfx_text_c(320, 195, 0.9f, C_BLUE, l); }
        else gfx_text_c(320, 195, 0.9f, C_DIM, "You will be paired with the next player in the queue");
        /* little spinner of dots */
        for (int i = 0; i < 8; i++) {
            float a = (frame_no / 6 + i) * 0.785398f;
            float k = 0.35f + 0.65f * ((i + (int)(frame_no / 6)) % 8) / 8.0f;
            gfx_sprite(SPR_DOT, 320 + cosf(a) * 22 - 5, 250 + sinf(a) * 22 - 5, 10, 10, RGBA(0x35, 0xA6, 0xF2, (int)(255 * k)));
        }
    }
    bottom_bar(wait_phase == 2 ? "A back" : "B cancel");
    int back = pill(502, 10, 126, 34, wait_phase == 2 ? "Back" : "Cancel", 1, 0.85f);
    if (back || (in_down & (IN_B | IN_HOME)) || (wait_phase == 2 && (in_down & IN_A))) { nc_close(); screen = S_LOBBY; foc = 0; }
}

/* ------------------------------------------------------------- keypad */
static const char KEYS[4][4][8] = {
    { "1", "2", "3", "Del" }, { "4", "5", "6", "Clear" }, { "7", "8", "9", "OK" }, { ".", "0", ":", "Cancel" },
};

static void keypad_finish(int ok)
{
    if (!ok) { screen = kp_return; foc = 0; return; }
    if (kp_mode == KP_ADDR) {
        if (kp_buf[0]) { parse_server(kp_buf); save_server(); }
        screen = kp_return; foc = 0;
    } else {
        if (!kp_buf[0]) return;
        online_connect(kp_buf);
    }
}

static void screen_keypad(void)
{
    const float kx = 190, ky = 160, kw = 72, kh = 46, kg = 8;
    int allow_addr = kp_mode == KP_ADDR;
    if (ptr_valid) for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (over(kx + c * (kw + kg), ky + r * (kh + kg), kw, kh)) foc = r * 4 + c;
    if (in_down & IN_LEFT) foc = foc % 4 ? foc - 1 : foc;
    if (in_down & IN_RIGHT) foc = foc % 4 < 3 ? foc + 1 : foc;
    if (in_down & IN_UP) foc = foc >= 4 ? foc - 4 : foc;
    if (in_down & IN_DOWN) foc = foc < 12 ? foc + 4 : foc;
    if (foc < 0 || foc > 15) foc = 0;

    gfx_bg();
    screen_title(kp_mode == KP_ADDR ? "Server address" : "Room number",
                 kp_mode == KP_ADDR ? "IP of the PC running server/server.js, e.g. 192.168.1.20:7777" : "Both players type the same number");
    card(190, 84, 4 * kw + 3 * kg, 56);
    char shown[96]; snprintf(shown, sizeof shown, "%.80s%s", kp_buf, (frame_no / 30) & 1 ? "|" : " ");
    gfx_text_c(190 + (4 * kw + 3 * kg) / 2, 98, 1.3f, C_INK_D, shown);

    int press = -1;
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
        float x = kx + c * (kw + kg), y = ky + r * (kh + kg);
        int idx = r * 4 + c, enabled = !(!allow_addr && (r == 3 && (c == 0 || c == 2)));
        int special = c == 3;
        if (special) {
            if (pill(x, y, kw, kh, KEYS[r][c], 1, 0.9f)) press = idx;
            if (foc == idx) gfx_nine(SPR_PILL_HI, x - 12, y - 12, kw + 24, kh + 24, C_WHITE);
        } else {
            gfx_nine(SPR_TILE, x, y, kw, kh, enabled ? C_WHITE : RGBA(255, 255, 255, 0x70));
            gfx_text_c(x + kw / 2, y + kh / 2 - GFX_CAP(1.3f) / 2, 1.3f, enabled ? C_INK_D : C_DIM, KEYS[r][c]);
            if (foc == idx && enabled) gfx_nine(SPR_TILE_HI, x - 14, y - 14, kw + 28, kh + 28, C_WHITE);
            if (enabled && over(x, y, kw, kh) && (in_down & IN_A)) press = idx;
        }
    }
    if (press < 0 && (in_down & IN_A) && !ptr_valid) press = foc;
    if (in_down & IN_MINUS) { size_t n = strlen(kp_buf); if (n) kp_buf[n - 1] = 0; }
    if (press >= 0) {
        int r = press / 4, c = press % 4; const char *k = KEYS[r][c];
        size_t n = strlen(kp_buf);
        if (c < 3) { if ((allow_addr || isdigit((unsigned char)k[0])) && n < (kp_mode == KP_ADDR ? 30 : 8)) { kp_buf[n] = k[0]; kp_buf[n + 1] = 0; } }
        else if (r == 0 && n) kp_buf[n - 1] = 0;
        else if (r == 1) kp_buf[0] = 0;
        else if (r == 2) { keypad_finish(1); return; }
        else if (r == 3) { keypad_finish(0); return; }
    }
    bottom_bar("A press key   -  delete   B cancel");
    if (in_down & (IN_B | IN_HOME)) keypad_finish(0);
}

/* ------------------------------------------------------- play / review */
static void common_board_input(void)
{
    int ps = pointer_to_square_flip();
    if (ps >= 0) cur_sq = ps;
    int f = FILE_OF(cur_sq), r = RANK_OF(cur_sq);
    if (screen == S_PLAY) {
        int df = ((in_down & IN_RIGHT) ? 1 : 0) - ((in_down & IN_LEFT) ? 1 : 0);
        int dr = ((in_down & IN_UP) ? 1 : 0) - ((in_down & IN_DOWN) ? 1 : 0);
        if (flipped) { df = -df; dr = -dr; }
        f += df; r += dr;
        if (f < 0) f = 0;
        if (f > 7) f = 7;
        if (r < 0) r = 0;
        if (r > 7) r = 7;
        cur_sq = SQ(f, r);
    }
    if (in_down & IN_2) flipped = !flipped;
}

static int a_on_board(void) { return (in_down & IN_A) && (!ptr_valid || pointer_to_square_flip() >= 0); }

static void leave_game(void)
{
    think_cancel(); analysing = 0;
    if (online) net_leave();
    screen = S_MENU; foc = 0;
}

static void screen_play(void)
{
    if (online) net_pump();
    common_board_input();
    finish_think();
    if (promo_from >= 0) {
        int pick = -1;
        if (in_down & IN_A) {
            if (ptr_valid) for (int i = 0; i < 4; i++) if (hit(ptr_x, ptr_y, BX + (2 + i) * BS, BY + 3 * BS, BS, BS)) pick = i;
            if (!ptr_valid) pick = 0;
        }
        if (in_down & IN_B) promo_from = -1;
        if (pick >= 0) {
            for (int i = 0; i < legal_n; i++)
                if (M_FROM(legal[i]) == promo_from && M_TO(legal[i]) == promo_to && M_PROMO(legal[i]) == (int)PROMO_ORDER[pick]) {
                    promo_from = -1; play_move(legal[i]); break;
                }
        }
    } else if (!T.running && !game_over_now() && G->pos.side == human) {
        if (a_on_board()) {
            int pc = G->pos.sq[cur_sq];
            if (pc && COLOR(pc) == human) sel_sq = (sel_sq == cur_sq) ? -1 : cur_sq;
            else if (sel_sq >= 0) {
                Move found = NOMOVE;
                for (int i = 0; i < legal_n; i++) if (M_FROM(legal[i]) == sel_sq && M_TO(legal[i]) == cur_sq) { found = legal[i]; if (!M_PROMO(found) || M_PROMO(found) == QUEEN) break; }
                if (found != NOMOVE) {
                    if (M_PROMO(found)) { promo_from = sel_sq; promo_to = cur_sq; }
                    else play_move(found);
                } else sel_sq = -1;
            }
        }
        if (in_down & IN_B) sel_sq = -1;
    }
    int do_undo = 0, do_hint = 0, do_resign = 0, do_draw = 0;
    if (!online) {
        if (in_down & IN_MINUS) do_undo = 1;
        if ((in_down & IN_1) && !(T.running && !analysing)) do_hint = 1;
    } else {
        if (in_down & IN_MINUS) do_resign = 1;
        if (in_down & IN_PLUS) do_draw = 1;
    }

    gfx_bg();
    draw_eval_bar(); draw_board(); draw_panel(); draw_status();
    /* panel buttons */
    const float by = PY + PH - 40, bx = PX + 12, bw = 52, gap = 8;
    int blocked = promo_from >= 0;
    if (!online) {
        if (pill(bx, by, bw, 28, "Undo", !blocked, 0.78f)) do_undo = 1;
        if (pill(bx + bw + gap, by, bw, 28, T.running && analysing ? "Stop" : "Hint", !blocked, 0.78f)) do_hint = !(T.running && !analysing);
        if (pill(bx + 2 * (bw + gap), by, bw, 28, "Flip", !blocked, 0.78f)) flipped = !flipped;
    } else {
        if (pill(bx, by, bw, 28, resign_arm ? "Sure?" : "Resign", !online_over && status == ST_PLAYING, 0.74f)) do_resign = 1;
        if (pill(bx + bw + gap, by, bw, 28, opp_draw ? "Accept" : my_draw ? "Sent" : "Draw", !online_over && status == ST_PLAYING && !my_draw, 0.74f)) do_draw = 1;
        if (pill(bx + 2 * (bw + gap), by, bw, 28, "Flip", 1, 0.78f)) flipped = !flipped;
    }
    draw_promo();

    if (do_undo) {                                   /* take back to the human's previous turn */
        think_cancel(); analysing = 0;
        int n = G->total;
        if (n > 0) { n -= (G->pos.side == human) ? 2 : 1; if (n < 0) n = 0; G->total = G->pos.nply; game_goto(G, n); G->total = n; eval_valid = 0; refresh(); }
    }
    if (do_hint) start_analysis();
    if (do_resign && !online_over && status == ST_PLAYING) {
        if (resign_arm) { nc_send("RESIGN"); set_over("You resigned"); resign_arm = 0; }
        else resign_arm = 1;
    }
    if (do_draw && !online_over && status == ST_PLAYING) { nc_send("DRAW"); if (!opp_draw) my_draw = 1; }
    if (!online && !T.running && status == ST_PLAYING && G->pos.side != human) engine_move_now();

    int menu = pill(502, 10, 126, 34, "Wii Menu", 1, 0.85f);
    if (menu || (in_down & IN_HOME)) leave_game();
}

static void review_step(int n)
{
    int target = G->pos.nply + n;
    if (target < 0) target = 0;
    if (target > G->total) target = G->total;
    think_cancel(); analysing = 0;
    game_goto(G, target);
    eval_valid = 0; refresh();
}

static void screen_review(void)
{
    common_board_input();
    finish_think();
    if (in_down & IN_RIGHT) review_step(1);
    if (in_down & IN_LEFT) review_step(-1);
    if (in_down & IN_UP) review_step(-1000);
    if (in_down & IN_DOWN) review_step(1000);
    if (in_down & IN_PLUS) { int g = game_sel + 1; if (g < pgn_n) { game_sel = g; open_game(g); } }
    if (in_down & IN_MINUS) { int g = game_sel - 1; if (g >= 0) { game_sel = g; open_game(g); } }
    if (in_down & IN_1) start_analysis();
    if (clicked(PX, MOVE_Y, PW, MOVE_ROWS * MOVE_RH)) {        /* pointer click on the move list */
        int row = move_first_row() + (ptr_y - MOVE_Y) / MOVE_RH, col = ptr_x >= PX + 52 + 66 ? 1 : 0;
        int ply = row * 2 + col;
        if (ply < G->total) { think_cancel(); game_goto(G, ply + 1); eval_valid = 0; refresh(); }
    }

    gfx_bg();
    draw_eval_bar(); draw_board(); draw_panel(); draw_status();
    const float bw = 40, gap = 6, by1 = PY + PH - 76, by2 = PY + PH - 40, bx = PX + 12;
    if (pill(bx, by1, bw, 28, "|<", 1, 0.8f)) review_step(-1000);
    if (pill(bx + (bw + gap), by1, bw, 28, "<", 1, 0.9f)) review_step(-1);
    if (pill(bx + 2 * (bw + gap), by1, bw, 28, ">", 1, 0.9f)) review_step(1);
    if (pill(bx + 3 * (bw + gap), by1, bw, 28, ">|", 1, 0.8f)) review_step(1000);
    if (pill(bx, by2, 84, 28, T.running ? "Stop" : "Analyse", 1, 0.78f)) start_analysis();
    if (pill(bx + 92, by2, 84, 28, "Flip", 1, 0.78f)) flipped = !flipped;

    int back = pill(502, 10, 126, 34, "Games", 1, 0.85f);
    if (back || (in_down & (IN_B | IN_HOME))) { think_cancel(); screen = S_GAMES; }
}

/* ------------------------------------------------------------------ main */
int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    gfx_init();
    WPAD_Init();
    PAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, SCREEN_W, SCREEN_H);
    SYS_SetResetCallback(on_reset);
    SYS_SetPowerCallback(on_power);
    WPAD_SetPowerButtonCallback((WPADShutdownCallback)on_power);
    sd_ok = fatInitDefault() ? 1 : 0;

    eng_init();
    int mb = eng_set_hash(8);
    (void)mb;
    openings_load(openings_bin, openings_bin_size);
    G = (Game *)memalign(32, sizeof(Game));
    memset(G, 0, sizeof(Game));
    game_reset(G, NULL);
    refresh();
    load_server();
    const char *nm = getenv("WC_NAME");
    if (nm && *nm) snprintf(my_name, sizeof my_name, "%s", nm);
    else snprintf(my_name, sizeof my_name, "Wii-%04X", (unsigned)(gettime() & 0xFFFF));

    while (!want_exit) {
        poll_input();
        switch (screen) {
        case S_MENU:   screen_menu(); break;
        case S_FILES:  screen_files(); break;
        case S_GAMES:  screen_games(); break;
        case S_PLAY:   screen_play(); break;
        case S_REVIEW: screen_review(); break;
        case S_LOBBY:  screen_lobby(); break;
        case S_KEYPAD: screen_keypad(); break;
        case S_WAIT:   screen_wait(); break;
        }
        draw_pointer();
        gfx_end();
        frame_no++;
    }
    think_cancel();
    nc_close();
    return 0;
}
