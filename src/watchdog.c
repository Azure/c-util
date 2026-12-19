// Copyright (C) Microsoft Corporation. All rights reserved.

#include <inttypes.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#endif

#include "c_logging/logger.h"

#include "c_pal/gballoc_hl.h"
#include "c_pal/gballoc_hl_redirect.h"
#include "c_pal/interlocked.h"
#include "c_pal/interlocked_hl.h"
#include "c_pal/sync.h"
#include "c_pal/threadapi.h"
#include "c_pal/threadpool.h"
#include "c_pal/log_critical_and_terminate.h"
#include "c_util/rc_string.h"
#include "c_pal/thandle.h"
#include "c_pal/sm.h"

#include "c_util/watchdog.h"



typedef struct WATCHDOG_TAG
{
    WATCHDOG_EXPIRED_CALLBACK callback;
    void* context;

    SM_HANDLE state;
    uint32_t timeout_ms;
    THANDLE(THREADPOOL_TIMER) timer;
    THANDLE(RC_STRING) message;
} WATCHDOG;

static void watchdog_expired_callback(void* context)
{

    if (context == NULL)
    {
        /*Codes_SRS_WATCHDOG_42_027: [ If context is NULL then watchdog_expired_callback shall terminate the process. ]*/
        LogCriticalAndTerminate("Invalid args: void* context=%p",
            context);
    }
    else
    {
        WATCHDOG_HANDLE handle = context;
        /*Codes_SRS_WATCHDOG_45_009: [ watchdog_expired_callback shall call sm_exec_begin. ]*/
        /*Codes_SRS_WATCHDOG_45_010: [ if sm_exec_begin returns SM_EXEC_GRANTED, ]*/
        if (sm_exec_begin(handle->state) == SM_EXEC_GRANTED)
        {
            /*Codes_SRS_WATCHDOG_42_021: [ watchdog_expired_callback shall call callback with the context and message from watchdog_start. ]*/
            const char * message_string = handle->message == NULL ? "" : handle->message->string;
            LogError("Watchdog timer %p fired! message=%s", handle, message_string);
            handle->callback(handle->context, message_string);
            /*Codes_SRS_WATCHDOG_45_002: [ watchdog_expired_callback shall sm_exec_end ]*/
            sm_exec_end(handle->state);
        }
        else
        {
            LogVerbose("Watchdog timer %p fired when not running", handle);
        }
    }
}

WATCHDOG_HANDLE watchdog_start(THANDLE(THREADPOOL) threadpool, uint32_t timeout_ms, THANDLE(RC_STRING) message, WATCHDOG_EXPIRED_CALLBACK callback, void* context)
{
    WATCHDOG_HANDLE result;

    if (
        /*Codes_SRS_WATCHDOG_42_029: [ If threadpool is NULL then watchdog_start shall fail and return NULL. ]*/
        threadpool == NULL ||
        /*Codes_SRS_WATCHDOG_42_030: [ If callback is NULL then watchdog_start shall fail and return NULL. ]*/
        callback == NULL
        )
    {
        LogError("Invalid args: THANDLE(THREADPOOL) threadpool=%p, uint32_t timeout_ms=%" PRIu32 ", THANDLE(RC_STRING) message=%" PRI_RC_STRING ", WATCHDOG_EXPIRED_CALLBACK callback=%p, void* context=%p",
            threadpool, timeout_ms, RC_STRING_VALUE_OR_NULL(message), callback, context);
        result = NULL;
    }
    else
    {
        /*Codes_SRS_WATCHDOG_42_016: [ watchdog_start shall allocate memory for the WATCHDOG_HANDLE. ]*/
        result = malloc(sizeof(WATCHDOG));
        if (result == NULL)
        {
            /*Codes_SRS_WATCHDOG_42_019: [ If there are any errors then watchdog_start shall fail and return NULL. ]*/
            LogError("malloc(sizeof(WATCHDOG)) failed");
        }
        else
        {
            /*Codes_SRS_WATCHDOG_45_006: [ watchdog_start shall call sm_create to create an SM_HANDLE handle state. ]*/
            result->state = sm_create("watchdog");
            if (result->state == NULL)
            {
                /*Codes_SRS_WATCHDOG_42_019: [ If there are any errors then watchdog_start shall fail and return NULL. ]*/
                LogError("sm_create failed");
            }
            else
            {
                /*Codes_SRS_WATCHDOG_45_007: [ watchdog_start shall call sm_open_begin to move timer to the open state. ]*/
                if (sm_open_begin(result->state) != SM_EXEC_GRANTED)
                {
                    /*Codes_SRS_WATCHDOG_42_019: [ If there are any errors then watchdog_start shall fail and return NULL. ]*/
                    LogError("sm_open_begin failed");
                }
                else
                {
                    /*Codes_SRS_WATCHDOG_42_028: [ watchdog_start shall store the message. ]*/
                    THANDLE_INITIALIZE(RC_STRING)(&result->message, message);

                    result->callback = callback;
                    result->context = context;
                    result->timeout_ms = timeout_ms;

                    LogVerbose("Starting watchdog %p", result);
                    /*Codes_SRS_WATCHDOG_45_008: [ watchdog_start shall call sm_open_end to move timer to the open state. ]*/
                    sm_open_end(result->state, true);

                    /*Codes_SRS_WATCHDOG_42_018: [ watchdog_start shall create a timer that expires after timeout_ms by calling threadpool_timer_start with watchdog_expired_callback as the callback. ]*/
                    THANDLE(THREADPOOL_TIMER) timer = threadpool_timer_start(threadpool, timeout_ms, 0, watchdog_expired_callback, result);
                    if (timer == NULL)
                    {
                        /*Codes_SRS_WATCHDOG_42_019: [ If there are any errors then watchdog_start shall fail and return NULL. ]*/
                        LogError("threadpool_timer_start failed");
                    }
                    else
                    {
                        THANDLE_INITIALIZE_MOVE(THREADPOOL_TIMER)(&result->timer, &timer);
                        /*Codes_SRS_WATCHDOG_42_020: [ watchdog_start shall succeed and return the allocated handle. ]*/
                        goto all_ok;
                    }
                    THANDLE_ASSIGN(RC_STRING)(&result->message, NULL);
                }
                sm_destroy(result->state);
            }
            free(result);
            result = NULL;
        }
    }

all_ok:
    return result;
}


void watchdog_reset(WATCHDOG_HANDLE watchdog)
{
    if (watchdog == NULL)
    {
        /*Codes_SRS_WATCHDOG_42_031: [ If watchdog is NULL then watchdog_reset shall return. ]*/
        LogError("Invalid args: WATCHDOG_HANDLE watchdog=%p", watchdog);
    }
    else
    {
        LogVerbose("Stopping watchdog for reset %p", watchdog);

        /*Codes_SRS_WATCHDOG_45_011: [ watchdog_reset shall call sm_close_begin. ]*/
        if (sm_close_begin(watchdog->state) != SM_EXEC_GRANTED)
        {
            LogError("Watchdog could not be closed for reset");
        }
        else /*Codes_SRS_WATCHDOG_45_018: [ If sm_close_begin returns SM_EXEC_GRANTED, ]*/
        {
            /*Codes_SRS_WATCHDOG_42_033: [ watchdog_reset shall cancel the current timer by calling threadpool_timer_cancel. ]*/
            threadpool_timer_cancel(watchdog->timer);
            /*Codes_SRS_WATCHDOG_45_012: [ watchdog_reset shall call sm_close_end. ]*/
            sm_close_end(watchdog->state);
        }

        LogVerbose("Restarting watchdog %p", watchdog);
        /*Codes_SRS_WATCHDOG_45_013: [ watchdog_reset shall call sm_open_begin. ]*/
        if (sm_open_begin(watchdog->state) != SM_EXEC_GRANTED)
        {
            LogError("Watchdog could not be reopened for reset");
        }
        else
        {
            /*Codes_SRS_WATCHDOG_45_014: [ watchdog_reset shall call sm_open_end if sm_open_begin succeeds. ]*/
            sm_open_end(watchdog->state, true);

            /*Codes_SRS_WATCHDOG_42_035: [ watchdog_reset shall restart the timer by calling threadpool_timer_restart with the original timeout_ms from the call to start. ]*/
            (void)threadpool_timer_restart(watchdog->timer, watchdog->timeout_ms, 0);
        }
    }
}

void watchdog_stop(WATCHDOG_HANDLE watchdog)
{
    if (watchdog == NULL)
    {
        /*Codes_SRS_WATCHDOG_42_022: [ If watchdog is NULL then watchdog_stop shall return. ]*/
        LogError("Invalid args: WATCHDOG_HANDLE watchdog=%p", watchdog);
    }
    else
    {
        /*Codes_SRS_WATCHDOG_45_015: [ watchdog_stop shall call sm_close_begin. ]*/
        if (sm_close_begin(watchdog->state) != SM_EXEC_GRANTED)
        {
            LogError("Watchdog could not be closed for Stop");
        }
        else
        {
            /*Codes_SRS_WATCHDOG_45_016: [ watchdog_stop shall call sm_close_end if sm_close_begin succeeds. ]*/
            sm_close_end(watchdog->state);
        }

        /*Codes_SRS_WATCHDOG_42_024: [ watchdog_stop shall stop and cleanup the timer by decrementing timer reference count. ]*/
        THANDLE_ASSIGN(THREADPOOL_TIMER)(&watchdog->timer, NULL);

        /*Codes_SRS_WATCHDOG_45_017: [ watchdog_stop shall call sm_destroy. ]*/
        sm_destroy(watchdog->state);

        /*Codes_SRS_WATCHDOG_42_025: [ watchdog_stop shall free the watchdog. ]*/
        THANDLE_ASSIGN(RC_STRING)(&watchdog->message, NULL);
        free(watchdog);
    }
}

#define WATCHDOG_CRITICAL_DORMANT (-INT64_C(1))
#define WATCHDOG_CRITICAL_STOPPING (-INT64_C(2))

typedef struct WATCHDOG_CRITICAL_TAG
{
    volatile_atomic int64_t deadline_us;
    volatile_atomic int32_t changed;
    volatile_atomic int32_t ready;
#ifdef _WIN32
    LARGE_INTEGER ticks_per_second;
#endif
    THREAD_HANDLE worker;
    THANDLE(RC_STRING) message;
    WATCHDOG_EXPIRED_CALLBACK callback;
    void* context;
} WATCHDOG_CRITICAL;

static int64_t internal_watchdog_critical_now_us(WATCHDOG_CRITICAL_HANDLE watchdog)
{
#ifdef _WIN32
    LARGE_INTEGER now;
    (void)QueryPerformanceCounter(&now);
    return (int64_t)((double)now.QuadPart * 1000000.0 / (double)watchdog->ticks_per_second.QuadPart);
#else
    (void)watchdog;
    struct timespec now;
    return clock_gettime(CLOCK_MONOTONIC, &now) == 0
        ? (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000
        : -1;
#endif
}

static void internal_watchdog_critical_wait(WATCHDOG_CRITICAL_HANDLE watchdog, uint32_t timeout_ms)
{
    // The PAL wait logs on errors (including an interrupted futex wait). This path must not log.
#ifdef _WIN32
    int32_t unchanged = 0;
    if (!WaitOnAddress(&watchdog->changed, &unchanged, sizeof(unchanged), timeout_ms) && GetLastError() != ERROR_TIMEOUT)
#else
    struct timespec timeout = { timeout_ms / 1000, (timeout_ms % 1000) * 1000000L };
    if (syscall(SYS_futex, &watchdog->changed, FUTEX_WAIT_PRIVATE, 0,
        timeout_ms == UINT32_MAX ? NULL : &timeout, NULL, 0) < 0
        && errno != EAGAIN && errno != EINTR && errno != ETIMEDOUT)
#endif
    {
        // If the wait primitive fails, retry the state and deadline without busy-spinning.
        ThreadAPI_Sleep(1);
    }
}

static void internal_watchdog_critical_signal(WATCHDOG_CRITICAL_HANDLE watchdog)
{
    (void)interlocked_exchange(&watchdog->changed, 1);
    wake_by_address_single(&watchdog->changed);
}

static int internal_watchdog_critical_worker(void* context)
{
    WATCHDOG_CRITICAL_HANDLE watchdog = context;
    (void)interlocked_exchange(&watchdog->ready, 1);
    wake_by_address_single(&watchdog->ready);

    for (;;)
    {
        // Clear before sampling the deadline so a concurrent update cannot be lost before the wait.
        (void)interlocked_exchange(&watchdog->changed, 0);
        int64_t deadline_us = interlocked_add_64(&watchdog->deadline_us, 0);
        if (deadline_us == WATCHDOG_CRITICAL_STOPPING)
        {
            break;
        }
        else if (deadline_us == WATCHDOG_CRITICAL_DORMANT)
        {
            internal_watchdog_critical_wait(watchdog, UINT32_MAX);
        }
        else
        {
            int64_t now_us = internal_watchdog_critical_now_us(watchdog);
            if (now_us < 0 || now_us >= deadline_us)
            {
                /*Codes_SRS_WATCHDOG_88_006: [ The worker shall claim an expired deadline at most once and invoke the callback with the stored context and message. ]*/
                if (interlocked_compare_exchange_64(&watchdog->deadline_us, WATCHDOG_CRITICAL_DORMANT, deadline_us) == deadline_us)
                {
                    /*Codes_SRS_WATCHDOG_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
                    watchdog->callback(watchdog->context, watchdog->message == NULL ? "" : watchdog->message->string);
                }
            }
            else
            {
                uint64_t remaining_ms = ((uint64_t)(deadline_us - now_us) + 999) / 1000;
                // UINT32_MAX is the indefinite wait, not a usable finite wait.
                internal_watchdog_critical_wait(watchdog, remaining_ms >= UINT32_MAX ? UINT32_MAX - 1 : (uint32_t)remaining_ms);
            }
        }
    }

    return 0;
}

WATCHDOG_CRITICAL_HANDLE watchdog_critical_create(THANDLE(RC_STRING) message, WATCHDOG_EXPIRED_CALLBACK callback, void* context)
{
    WATCHDOG_CRITICAL_HANDLE result;
    if (callback == NULL)
    {
        /*Codes_SRS_WATCHDOG_88_001: [ If callback is NULL, watchdog_critical_create shall fail and return NULL. ]*/
        LogError("Invalid argument: WATCHDOG_EXPIRED_CALLBACK callback is NULL");
        result = NULL;
    }
    else
    {
        result = malloc(sizeof(WATCHDOG_CRITICAL));
        if (result == NULL)
        {
            LogError("malloc(sizeof(WATCHDOG_CRITICAL)) failed");
        }
        else
        {
            /*Codes_SRS_WATCHDOG_88_002: [ watchdog_critical_create shall retain the message, store the callback and context, and return a dormant watchdog with a started worker. ]*/
            THANDLE_INITIALIZE(RC_STRING)(&result->message, message);
            result->callback = callback;
            result->context = context;
            (void)interlocked_exchange_64(&result->deadline_us, WATCHDOG_CRITICAL_DORMANT);
            (void)interlocked_exchange(&result->changed, 0);
            (void)interlocked_exchange(&result->ready, 0);
#ifdef _WIN32
            (void)QueryPerformanceFrequency(&result->ticks_per_second);
#endif

            /*Codes_SRS_WATCHDOG_88_007: [ The critical watchdog worker shall be dedicated to the watchdog and independent of ordinary watchdog callbacks. ]*/
            if (ThreadAPI_Create(&result->worker, internal_watchdog_critical_worker, result) != THREADAPI_OK)
            {
                LogError("Could not start the critical watchdog worker");
                THANDLE_ASSIGN(RC_STRING)(&result->message, NULL);
                free(result);
                result = NULL;
            }
            else if (InterlockedHL_WaitForValue(&result->ready, 1, UINT32_MAX) != INTERLOCKED_HL_OK)
            {
                /*Codes_SRS_WATCHDOG_88_003: [ On failure, watchdog_critical_create shall release any resources it acquired and return NULL. ]*/
                LogError("Could not wait for the critical watchdog worker to start");
                watchdog_critical_destroy(result);
                result = NULL;
            }
        }
    }
    return result;
}

static int internal_watchdog_critical_set_deadline(WATCHDOG_CRITICAL_HANDLE watchdog, int64_t deadline_us)
{
    int result = MU_FAILURE;
    int64_t previous_deadline = interlocked_add_64(&watchdog->deadline_us, 0);
    while (previous_deadline != WATCHDOG_CRITICAL_STOPPING)
    {
        int64_t observed_deadline = interlocked_compare_exchange_64(&watchdog->deadline_us, deadline_us, previous_deadline);
        if (observed_deadline == previous_deadline)
        {
            internal_watchdog_critical_signal(watchdog);
            result = 0;
            break;
        }
        previous_deadline = observed_deadline;
    }
    return result;
}

int watchdog_critical_arm(WATCHDOG_CRITICAL_HANDLE watchdog, uint32_t timeout_ms)
{
    /*Codes_SRS_WATCHDOG_88_010: [ If watchdog is NULL, watchdog_critical_arm and watchdog_critical_disarm shall return a nonzero value without logging. ]*/
    int result = MU_FAILURE;
    if (watchdog != NULL)
    {
        int64_t now_us = internal_watchdog_critical_now_us(watchdog);
        if (now_us >= 0)
        {
            /*Codes_SRS_WATCHDOG_88_004: [ watchdog_critical_arm shall replace any pending deadline with a new one based on timeout_ms. ]*/
            /*Codes_SRS_WATCHDOG_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
            result = internal_watchdog_critical_set_deadline(watchdog, now_us + (int64_t)timeout_ms * 1000);
        }
    }
    return result;
}

int watchdog_critical_disarm(WATCHDOG_CRITICAL_HANDLE watchdog)
{
    /*Codes_SRS_WATCHDOG_88_010: [ If watchdog is NULL, watchdog_critical_arm and watchdog_critical_disarm shall return a nonzero value without logging. ]*/
    /*Codes_SRS_WATCHDOG_88_005: [ watchdog_critical_disarm shall cancel a pending deadline that the worker has not yet claimed. ]*/
    /*Codes_SRS_WATCHDOG_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
    return watchdog == NULL ? MU_FAILURE : internal_watchdog_critical_set_deadline(watchdog, WATCHDOG_CRITICAL_DORMANT);
}

void watchdog_critical_destroy(WATCHDOG_CRITICAL_HANDLE watchdog)
{
    if (watchdog == NULL)
    {
        LogError("Invalid argument: WATCHDOG_CRITICAL_HANDLE watchdog is NULL");
    }
    else
    {
        /*Codes_SRS_WATCHDOG_88_009: [ watchdog_critical_destroy shall cancel pending expiry and wait for the worker to exit before releasing the watchdog. ]*/
        (void)interlocked_exchange_64(&watchdog->deadline_us, WATCHDOG_CRITICAL_STOPPING);
        internal_watchdog_critical_signal(watchdog);
        if (ThreadAPI_Join(watchdog->worker, NULL) != THREADAPI_OK)
        {
            LogError("Could not join the critical watchdog worker; watchdog resources cannot be safely released");
        }
        else
        {
            THANDLE_ASSIGN(RC_STRING)(&watchdog->message, NULL);
            free(watchdog);
        }
    }
}
