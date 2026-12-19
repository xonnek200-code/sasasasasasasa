/* PC test harness: minimal stand-in for libogc so the real main.c can run headless. */
#ifndef HOST_GCCORE_H
#define HOST_GCCORE_H
#include <stdint.h>
#include <stddef.h>
#include <malloc.h>
#include <pthread.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef float f32;
#define TRUE 1
#define FALSE 0
typedef pthread_t lwp_t;
int  LWP_CreateThread(lwp_t *t, void *(*fn)(void *), void *arg, void *stack, u32 size, u8 prio);
int  LWP_JoinThread(lwp_t t, void **ret);
typedef void (*resetcallback)(u32 irq, void *ctx);
void SYS_SetResetCallback(resetcallback cb);
void SYS_SetPowerCallback(void (*cb)(void));
#endif
