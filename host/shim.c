/* PC test harness: input scripting, threads, clock.  See Makefile.host `make -f Makefile.host ui`.
 *
 * WC_SCRIPT=file drives the program.  One command per line, '#' comments:
 *   wait N          run N frames          idle MS       keep running frames for MS milliseconds (engine, network)
 *   sleep MS        block the whole program for MS (use idle instead unless you want to stall the UI)
 *   ptr X Y [ANG]   pointer position      noptr         pointer off
 *   press A|B|UP|DOWN|LEFT|RIGHT|PLUS|MINUS|1|2|HOME     press for one frame (then one frame of release)
 *   click X Y       ptr + press A         shot FILE.ppm save the current frame
 *   exit            quit                  say TEXT      print to stdout (for sync with the other client)
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <time.h>
#include <gccore.h>
#include <fat.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

extern void host_save_ppm(const char *path);

static FILE *script;
static u32 w_down, p_down;
static ir_t g_ir;
static int wait_frames;
static u64 idle_until;

u64 gettime(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return ((u64)t.tv_sec * 1000 + t.tv_nsec / 1000000) * 60750ULL; }

int LWP_CreateThread(lwp_t *t, void *(*fn)(void *), void *arg, void *stack, u32 size, u8 prio)
{ (void)stack; (void)size; (void)prio; return pthread_create(t, NULL, fn, arg); }
int LWP_JoinThread(lwp_t t, void **ret) { return pthread_join(t, ret); }

static resetcallback reset_cb; static void (*power_cb)(void);
void SYS_SetResetCallback(resetcallback cb) { reset_cb = cb; }
void SYS_SetPowerCallback(void (*cb)(void)) { power_cb = cb; }
void WPAD_SetPowerButtonCallback(WPADShutdownCallback cb) { (void)cb; }
int  fatInitDefault(void) { return 1; }
int  WPAD_Init(void) { const char *s = getenv("WC_SCRIPT"); if (s) script = fopen(s, "r"); return 0; }
int  PAD_Init(void) { return 0; }
int  WPAD_SetDataFormat(int c, int f) { (void)c; (void)f; return 0; }
int  WPAD_SetVRes(int c, u32 w, u32 h) { (void)c; (void)w; (void)h; return 0; }
u32  PAD_ScanPads(void) { return 0; }
u32  PAD_ButtonsDown(int c) { (void)c; return p_down; }
u32  WPAD_ButtonsDown(int c) { (void)c; return w_down; }
void WPAD_IR(int c, ir_t *ir) { (void)c; *ir = g_ir; }

static u32 button(const char *n)
{
    static const struct { const char *n; u32 v; } T[] = { { "A", WPAD_BUTTON_A }, { "B", WPAD_BUTTON_B }, { "UP", WPAD_BUTTON_UP }, { "DOWN", WPAD_BUTTON_DOWN },
        { "LEFT", WPAD_BUTTON_LEFT }, { "RIGHT", WPAD_BUTTON_RIGHT }, { "PLUS", WPAD_BUTTON_PLUS }, { "MINUS", WPAD_BUTTON_MINUS },
        { "1", WPAD_BUTTON_1 }, { "2", WPAD_BUTTON_2 }, { "HOME", WPAD_BUTTON_HOME } };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strcasecmp(n, T[i].n)) return T[i].v;
    fprintf(stderr, "script: unknown button %s\n", n); return 0;
}

int WPAD_ScanPads(void)
{
    w_down = 0;
    if (!script) return 0;
    if (idle_until && gettime() < idle_until) { usleep(4000); return 0; }
    idle_until = 0;
    if (wait_frames > 0) { wait_frames--; return 0; }
    char line[512];
    while (fgets(line, sizeof line, script)) {
        char a[256] = "", b[64] = ""; float x = 0, y = 0, ang = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        if (sscanf(line, "wait %d", &wait_frames) == 1) { wait_frames--; return 0; }
        int ms; if (sscanf(line, "sleep %d", &ms) == 1) { usleep(ms * 1000); continue; }
        if (sscanf(line, "idle %d", &ms) == 1) { idle_until = gettime() + (u64)ms * 60750ULL; return 0; }   /* keep running frames (network, engine) */
        int n = sscanf(line, "ptr %f %f %f", &x, &y, &ang);
        if (n >= 2) { g_ir.valid = 1; g_ir.x = x; g_ir.y = y; g_ir.angle = n == 3 ? ang : 0; continue; }
        if (!strcmp(line, "noptr")) { g_ir.valid = 0; continue; }
        if (sscanf(line, "press %63s", b) == 1) { w_down = button(b); return 0; }
        if (sscanf(line, "click %f %f", &x, &y) == 2) { g_ir.valid = 1; g_ir.x = x; g_ir.y = y; w_down = WPAD_BUTTON_A; return 0; }
        if (sscanf(line, "shot %255s", a) == 1) { host_save_ppm(a); continue; }
        if (!strncmp(line, "say ", 4)) { puts(line + 4); fflush(stdout); continue; }
        if (!strcmp(line, "exit")) { if (power_cb) power_cb(); return 0; }
        fprintf(stderr, "script: bad line '%s'\n", line);
    }
    if (power_cb) power_cb();                       /* script finished */
    return 0;
}
