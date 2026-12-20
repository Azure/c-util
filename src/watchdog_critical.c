// Copyright (C) Microsoft Corporation. All rights reserved.

#include <stdint.h>

#include "macro_utils/macro_utils.h"
#include "c_logging/logger.h"

#include "c_pal/gballoc_hl.h"
#include "c_pal/gballoc_hl_redirect.h"
#include "c_pal/interlocked.h"
#include "c_pal/interlocked_hl.h"
#include "c_pal/sync.h"
#include "c_pal/thandle.h"
#include "c_pal/threadapi.h"
#include "c_pal/timer.h"

#include "c_util/rc_string.h"
#include "c_util/watchdog_critical.h"

#define WATCHDOG_CRITICAL_DORMANT (-INT64_C(1))
#define WATCHDOG_CRITICAL_STOPPING (-INT64_C(2))

typedef struct WATCHDOG_CRITICAL_TAG
{
    volatile_atomic int64_t deadline_us;
    volatile_atomic int32_t changed;
    volatile_atomic int32_t ready;
    TIMER_HANDLE timer;
    THREAD_HANDLE worker;
    THANDLE(RC_STRING) message;
    WATCHDOG_CRITICAL_EXPIRED_CALLBACK callback;
    void* context;
} WATCHDOG_CRITICAL;

static int64_t internal_watchdog_critical_now_us(WATCHDOG_CRITICAL_HANDLE watchdog)
{
    double elapsed_ms = timer_get_elapsed_ms_no_log(watchdog->timer);
    return elapsed_ms < 0 ? -1 : (int64_t)(elapsed_ms * 1000.0);
}

static void internal_watchdog_critical_wait(WATCHDOG_CRITICAL_HANDLE watchdog, uint32_t timeout_ms)
{
    if (wait_on_address_no_log(&watchdog->changed, 0, timeout_ms) == WAIT_ON_ADDRESS_ERROR)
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
                /*Codes_SRS_WATCHDOG_CRITICAL_88_006: [ The worker shall claim an expired deadline at most once and invoke the callback with the stored context and message. ]*/
                if (interlocked_compare_exchange_64(&watchdog->deadline_us, WATCHDOG_CRITICAL_DORMANT, deadline_us) == deadline_us)
                {
                    /*Codes_SRS_WATCHDOG_CRITICAL_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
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

WATCHDOG_CRITICAL_HANDLE watchdog_critical_create(THANDLE(RC_STRING) message, WATCHDOG_CRITICAL_EXPIRED_CALLBACK callback, void* context)
{
    WATCHDOG_CRITICAL_HANDLE result;
    if (callback == NULL)
    {
        /*Codes_SRS_WATCHDOG_CRITICAL_88_001: [ If callback is NULL, watchdog_critical_create shall fail and return NULL. ]*/
        LogError("Invalid argument: WATCHDOG_CRITICAL_EXPIRED_CALLBACK callback is NULL");
        result = NULL;
    }
    else
    {
        result = malloc(sizeof(WATCHDOG_CRITICAL));
        if (result == NULL)
        {
            LogError("malloc(sizeof(WATCHDOG_CRITICAL)) failed");
        }
        else if ((result->timer = timer_create_new()) == NULL)
        {
            /*Codes_SRS_WATCHDOG_CRITICAL_88_003: [ On failure, watchdog_critical_create shall release any resources it acquired and return NULL. ]*/
            LogError("Could not create the critical watchdog's monotonic timer");
            free(result);
            result = NULL;
        }
        else
        {
            /*Codes_SRS_WATCHDOG_CRITICAL_88_002: [ watchdog_critical_create shall retain the message, store the callback and context, and return a dormant watchdog with a started worker. ]*/
            THANDLE_INITIALIZE(RC_STRING)(&result->message, message);
            result->callback = callback;
            result->context = context;
            (void)interlocked_exchange_64(&result->deadline_us, WATCHDOG_CRITICAL_DORMANT);
            (void)interlocked_exchange(&result->changed, 0);
            (void)interlocked_exchange(&result->ready, 0);

            /*Codes_SRS_WATCHDOG_CRITICAL_88_007: [ The critical watchdog worker shall be dedicated to the watchdog and independent of ordinary watchdog callbacks. ]*/
            if (ThreadAPI_Create(&result->worker, internal_watchdog_critical_worker, result) != THREADAPI_OK)
            {
                LogError("Could not start the critical watchdog worker");
                THANDLE_ASSIGN(RC_STRING)(&result->message, NULL);
                timer_destroy(result->timer);
                free(result);
                result = NULL;
            }
            else if (InterlockedHL_WaitForValue(&result->ready, 1, UINT32_MAX) != INTERLOCKED_HL_OK)
            {
                /*Codes_SRS_WATCHDOG_CRITICAL_88_003: [ On failure, watchdog_critical_create shall release any resources it acquired and return NULL. ]*/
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
    /*Codes_SRS_WATCHDOG_CRITICAL_88_010: [ If watchdog is NULL, watchdog_critical_arm and watchdog_critical_disarm shall return a nonzero value without logging. ]*/
    int result = MU_FAILURE;
    if (watchdog != NULL)
    {
        int64_t now_us = internal_watchdog_critical_now_us(watchdog);
        /*Codes_SRS_WATCHDOG_CRITICAL_88_011: [ If the monotonic clock cannot be read, watchdog_critical_arm shall return a nonzero value without changing the pending deadline or logging. ]*/
        if (now_us >= 0)
        {
            /*Codes_SRS_WATCHDOG_CRITICAL_88_004: [ watchdog_critical_arm shall replace any pending deadline with a new one based on timeout_ms. ]*/
            /*Codes_SRS_WATCHDOG_CRITICAL_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
            result = internal_watchdog_critical_set_deadline(watchdog, now_us + (int64_t)timeout_ms * 1000);
        }
    }
    return result;
}

int watchdog_critical_disarm(WATCHDOG_CRITICAL_HANDLE watchdog)
{
    /*Codes_SRS_WATCHDOG_CRITICAL_88_010: [ If watchdog is NULL, watchdog_critical_arm and watchdog_critical_disarm shall return a nonzero value without logging. ]*/
    /*Codes_SRS_WATCHDOG_CRITICAL_88_005: [ watchdog_critical_disarm shall cancel a pending deadline that the worker has not yet claimed. ]*/
    /*Codes_SRS_WATCHDOG_CRITICAL_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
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
        /*Codes_SRS_WATCHDOG_CRITICAL_88_009: [ watchdog_critical_destroy shall cancel pending expiry and wait for the worker to exit before releasing the watchdog. ]*/
        (void)interlocked_exchange_64(&watchdog->deadline_us, WATCHDOG_CRITICAL_STOPPING);
        internal_watchdog_critical_signal(watchdog);
        if (ThreadAPI_Join(watchdog->worker, NULL) != THREADAPI_OK)
        {
            LogError("Could not join the critical watchdog worker; watchdog resources cannot be safely released");
        }
        else
        {
            THANDLE_ASSIGN(RC_STRING)(&watchdog->message, NULL);
            timer_destroy(watchdog->timer);
            free(watchdog);
        }
    }
}
