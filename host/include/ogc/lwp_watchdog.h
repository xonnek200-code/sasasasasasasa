#ifndef HOST_WATCHDOG_H
#define HOST_WATCHDOG_H
#include <gccore.h>
u64 gettime(void);
#define ticks_to_millisecs(t) ((u32)((t) / 60750ULL))
#endif
