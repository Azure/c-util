// Copyright (c) Microsoft Corporation. All rights reserved.

#ifndef WATCHDOG_CRITICAL_H
#define WATCHDOG_CRITICAL_H

#ifdef __cplusplus
#include <cstdint>
#else
#include <stdint.h>
#endif

#include "c_pal/thandle.h"

#include "c_util/rc_string.h"

#include "umock_c/umock_c_prod.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void(*WATCHDOG_CRITICAL_EXPIRED_CALLBACK)(void* context, const char* message);
typedef struct WATCHDOG_CRITICAL_TAG* WATCHDOG_CRITICAL_HANDLE;

MOCKABLE_FUNCTION(, WATCHDOG_CRITICAL_HANDLE, watchdog_critical_create, THANDLE(RC_STRING), message, WATCHDOG_CRITICAL_EXPIRED_CALLBACK, callback, void*, context);
MOCKABLE_FUNCTION(, int, watchdog_critical_arm, WATCHDOG_CRITICAL_HANDLE, watchdog, uint32_t, timeout_ms);
MOCKABLE_FUNCTION(, int, watchdog_critical_disarm, WATCHDOG_CRITICAL_HANDLE, watchdog);
MOCKABLE_FUNCTION(, void, watchdog_critical_destroy, WATCHDOG_CRITICAL_HANDLE, watchdog);

#ifdef __cplusplus
}
#endif

#endif // WATCHDOG_CRITICAL_H
