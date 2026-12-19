// Copyright (C) Microsoft Corporation. All rights reserved.

#ifndef WATCHDOG_H
#define WATCHDOG_H

#ifdef __cplusplus
#include <cstdint>
#else
#include <stdint.h>
#endif

#include "c_pal/threadpool.h"
#include "c_pal/thandle.h"

#include "c_util/rc_string.h"

#include "umock_c/umock_c_prod.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef void(*WATCHDOG_EXPIRED_CALLBACK)(void* context, const char* message);

typedef struct WATCHDOG_TAG* WATCHDOG_HANDLE;

MOCKABLE_FUNCTION(, WATCHDOG_HANDLE, watchdog_start, THANDLE(THREADPOOL), threadpool, uint32_t, timeout_ms, THANDLE(RC_STRING), message, WATCHDOG_EXPIRED_CALLBACK, callback, void*, context);
MOCKABLE_FUNCTION(, void, watchdog_reset, WATCHDOG_HANDLE, watchdog);
MOCKABLE_FUNCTION(, void, watchdog_stop, WATCHDOG_HANDLE, watchdog);

typedef struct WATCHDOG_CRITICAL_TAG* WATCHDOG_CRITICAL_HANDLE;

/* Creates a dormant watchdog with its own worker. A NULL message means an empty string. */
MOCKABLE_FUNCTION(, WATCHDOG_CRITICAL_HANDLE, watchdog_critical_create, THANDLE(RC_STRING), message, WATCHDOG_EXPIRED_CALLBACK, callback, void*, context);
/* A zero timeout is eligible for immediate expiry. Arm and disarm return 0 on success. */
MOCKABLE_FUNCTION(, int, watchdog_critical_arm, WATCHDOG_CRITICAL_HANDLE, watchdog, uint32_t, timeout_ms);
/* Cancels pending expiry, but does not wait for an expiry already claimed by the worker. */
MOCKABLE_FUNCTION(, int, watchdog_critical_disarm, WATCHDOG_CRITICAL_HANDLE, watchdog);
/* Waits for the worker to exit. Do not destroy from the callback or race destruction with external callers. */
MOCKABLE_FUNCTION(, void, watchdog_critical_destroy, WATCHDOG_CRITICAL_HANDLE, watchdog);

#ifdef __cplusplus
}
#endif

#endif // WATCHDOG_H
