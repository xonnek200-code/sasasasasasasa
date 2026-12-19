#ifndef HOST_WPAD_H
#define HOST_WPAD_H
#include <gccore.h>
enum { WPAD_BUTTON_2 = 1, WPAD_BUTTON_1 = 2, WPAD_BUTTON_B = 4, WPAD_BUTTON_A = 8, WPAD_BUTTON_MINUS = 16, WPAD_BUTTON_HOME = 128,
       WPAD_BUTTON_LEFT = 256, WPAD_BUTTON_RIGHT = 512, WPAD_BUTTON_DOWN = 1024, WPAD_BUTTON_UP = 2048, WPAD_BUTTON_PLUS = 4096 };
enum { PAD_BUTTON_LEFT = 1, PAD_BUTTON_RIGHT = 2, PAD_BUTTON_DOWN = 4, PAD_BUTTON_UP = 8, PAD_TRIGGER_Z = 16, PAD_TRIGGER_R = 32,
       PAD_TRIGGER_L = 64, PAD_BUTTON_A = 256, PAD_BUTTON_B = 512, PAD_BUTTON_X = 1024, PAD_BUTTON_Y = 2048, PAD_BUTTON_START = 4096 };
#define WPAD_CHAN_0 0
#define WPAD_FMT_BTNS_ACC_IR 2
typedef struct { int valid; float x, y, angle; } ir_t;
typedef void (*WPADShutdownCallback)(s32 chan);
int  WPAD_Init(void);
int  PAD_Init(void);
int  WPAD_SetDataFormat(int chan, int fmt);
int  WPAD_SetVRes(int chan, u32 w, u32 h);
int  WPAD_ScanPads(void);
u32  PAD_ScanPads(void);
u32  WPAD_ButtonsDown(int chan);
u32  PAD_ButtonsDown(int chan);
void WPAD_IR(int chan, ir_t *ir);
void WPAD_SetPowerButtonCallback(WPADShutdownCallback cb);
#endif
