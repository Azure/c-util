// Copyright (c) Microsoft. All rights reserved.
// Licensed under the MIT license.See LICENSE file in the project root for full license information.

#include <math.h>
#include <stdbool.h>
#include <inttypes.h>
#include <stdlib.h>

#include "macro_utils/macro_utils.h"
#include "testrunnerswitcher.h"

#include "c_pal/interlocked.h"
#include "c_pal/interlocked_hl.h"
#include "c_pal/threadapi.h"

#include "thread_notifications_lackey_dll/thread_notifications_lackey_dll.h"

void test_thread_notifications_callback_1(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason)
{
    (void)reason;
}

TEST_DEFINE_ENUM_TYPE(THREADAPI_RESULT, THREADAPI_RESULT_VALUES);
TEST_DEFINE_ENUM_TYPE(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_RESULT_VALUES);
MU_DEFINE_ENUM_STRINGS(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_VALUES);

#define BLOCKED_CALLBACK_STATE_VALUES \
    BLOCKED_CALLBACK_STATE_NOT_ENTERED, \
    BLOCKED_CALLBACK_STATE_ENTERED, \
    BLOCKED_CALLBACK_STATE_RETURNED

MU_DEFINE_ENUM(BLOCKED_CALLBACK_STATE, BLOCKED_CALLBACK_STATE_VALUES)
TEST_DEFINE_ENUM_TYPE(BLOCKED_CALLBACK_STATE, BLOCKED_CALLBACK_STATE_VALUES);

BEGIN_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)

TEST_SUITE_INITIALIZE(suite_init)
{
}

TEST_SUITE_CLEANUP(suite_cleanup)
{
}

TEST_FUNCTION_INITIALIZE(method_init)
{
}

TEST_FUNCTION_CLEANUP(method_cleanup)
{
}

/* thread_notifications_lackey_dll_init_callback */

TEST_FUNCTION(thread_notifications_lackey_dll_init_callback_works)
{
    // arrange
    
    // act
    // assert
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    
    // clean
    thread_notifications_lackey_dll_deinit_callback();
}

#define N_THREADS 50
#define MAX_SLEEP_TIME 3000 // ms

static int test_thread_func(void* arg)
{
    (void)arg;

    uint32_t sleep_time = rand() * MAX_SLEEP_TIME / RAND_MAX;

    ThreadAPI_Sleep(sleep_time);

    return 0;
}

typedef struct THREAD_NOTIFICATION_STRUCT_TAG
{
    uint32_t tid;
    THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason;
} THREAD_NOTIFICATION_STRUCT;

static THREAD_HANDLE thread_handles[N_THREADS];
static volatile_atomic int32_t notifications_count;
static THREAD_NOTIFICATION_STRUCT thread_notifications[N_THREADS * 2];

void test_thread_notifications_callback_track_threads(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason)
{
    int32_t index = interlocked_increment(&notifications_count) - 1;
    thread_notifications[index].reason = reason;
    thread_notifications[index].tid = ThreadAPI_GetCurrentThreadId();
}

TEST_FUNCTION(MU_C3(thread_notifications_lackey_dll_attach_and_detach_of_, N_THREADS, works))
{
    // arrange
    (void)interlocked_exchange(&notifications_count, 0);
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_track_threads));

    for (uint32_t i = 0; i < N_THREADS; i++)
    {
        ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&thread_handles[i], test_thread_func, NULL));
    }

    // act
    for (uint32_t i = 0; i < N_THREADS; i++)
    {
        int dont_care;
        ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(thread_handles[i], &dont_care));
    }

    // assert
    uint32_t attach_count = 0;
    uint32_t detach_count = 0;
    ASSERT_ARE_EQUAL(int32_t, N_THREADS * 2, interlocked_add(&notifications_count, 0));
    for (uint32_t i = 0; i < N_THREADS * 2; i++)
    {
        switch (thread_notifications[i].reason)
        {
        default:
            ASSERT_FAIL("Wrong reason: %" PRI_MU_ENUM "", MU_ENUM_VALUE(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, thread_notifications[i].reason));
            break;

        case THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH:
            attach_count++;
            break;
        case THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH:
        {
            uint32_t j;

            // find the attach
            for (j = 0; j < i; j++)
            {
                if (
                    (thread_notifications[j].reason == THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH) &&
                    (thread_notifications[i].tid == thread_notifications[j].tid)
                    )
                {
                    break;
                }
            }

            if (j == i)
            {
                ASSERT_FAIL("Could not find attach for TID: %" PRIu32 "", thread_notifications[i].tid);
            }
            else
            {
                // clear the attach so that if we have the same TID show up again we match properly the attach and detach notifications
                thread_notifications[j].tid = 0;
            }

            detach_count++;
            break;
        }
        }
    }

    ASSERT_ARE_EQUAL(uint32_t, detach_count, attach_count);

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* thread_notifications_lackey_dll_deinit_callback */

#define BLOCKED_CALLBACK_DURATION_MS 1000

static volatile_atomic int32_t blocked_callback_thread_id;
static volatile_atomic int32_t blocked_callback_state;

static int test_thread_func_record_thread_id(void* arg)
{
    (void)arg;
    (void)interlocked_exchange(&blocked_callback_thread_id, (int32_t)ThreadAPI_GetCurrentThreadId());
    return 0;
}

// stays in the detach notification of the thread that ran test_thread_func_record_thread_id for BLOCKED_CALLBACK_DURATION_MS
static void test_thread_notifications_callback_block_detach(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason)
{
    if ((reason == THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH) &&
        ((uint32_t)interlocked_add(&blocked_callback_thread_id, 0) == ThreadAPI_GetCurrentThreadId()))
    {
        (void)InterlockedHL_SetAndWake(&blocked_callback_state, BLOCKED_CALLBACK_STATE_ENTERED);
        ThreadAPI_Sleep(BLOCKED_CALLBACK_DURATION_MS);
        (void)interlocked_exchange(&blocked_callback_state, BLOCKED_CALLBACK_STATE_RETURNED);
    }
}

TEST_FUNCTION(thread_notifications_lackey_dll_deinit_callback_waits_for_the_callback_call_in_progress)
{
    // arrange
    (void)interlocked_exchange(&blocked_callback_thread_id, 0);
    (void)interlocked_exchange(&blocked_callback_state, BLOCKED_CALLBACK_STATE_NOT_ENTERED);
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_block_detach));

    THREAD_HANDLE thread;
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&thread, test_thread_func_record_thread_id, NULL));

    // wait until the exiting thread is in the callback
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForNotValue(&blocked_callback_state, BLOCKED_CALLBACK_STATE_NOT_ENTERED, UINT32_MAX));

    // act
    thread_notifications_lackey_dll_deinit_callback();

    // assert
    ASSERT_ARE_EQUAL(BLOCKED_CALLBACK_STATE, BLOCKED_CALLBACK_STATE_RETURNED, (BLOCKED_CALLBACK_STATE)interlocked_add(&blocked_callback_state, 0));

    // cleanup
    int dont_care;
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(thread, &dont_care));
}

#define STRESS_CHURN_THREAD_COUNT 4
#define STRESS_INIT_DEINIT_CYCLES 10000
#define STRESS_CALLBACK_SPIN_COUNT 10000

static volatile_atomic int32_t stress_stop_churn;
static volatile_atomic int32_t stress_thread_create_failures;
static volatile_atomic int32_t stress_callbacks_started;
static volatile_atomic int32_t stress_callbacks_running;
static volatile_atomic int32_t stress_spin_count;

static int test_thread_func_do_nothing(void* arg)
{
    (void)arg;
    return 0;
}

// starts and joins short lived threads until stress_stop_churn is set
static int test_thread_func_churn_threads(void* arg)
{
    (void)arg;
    while (interlocked_add(&stress_stop_churn, 0) == 0)
    {
        THREAD_HANDLE thread;
        if (ThreadAPI_Create(&thread, test_thread_func_do_nothing, NULL) != THREADAPI_OK)
        {
            (void)interlocked_increment(&stress_thread_create_failures);
        }
        else
        {
            int dont_care;
            (void)ThreadAPI_Join(thread, &dont_care);
        }
    }
    return 0;
}

static void test_thread_notifications_callback_stress(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason)
{
    (void)reason;
    (void)interlocked_increment(&stress_callbacks_running);
    (void)interlocked_increment(&stress_callbacks_started);

    // stay in the callback for a while so that thread_notifications_lackey_dll_deinit_callback overlaps the call
    for (uint32_t i = 0; i < STRESS_CALLBACK_SPIN_COUNT; i++)
    {
        (void)interlocked_increment(&stress_spin_count);
    }

    (void)interlocked_decrement(&stress_callbacks_running);
}

TEST_FUNCTION(thread_notifications_lackey_dll_init_deinit_cycles_while_threads_start_and_exit_leave_no_callback_call_running)
{
    // arrange
    (void)interlocked_exchange(&stress_stop_churn, 0);
    (void)interlocked_exchange(&stress_thread_create_failures, 0);
    (void)interlocked_exchange(&stress_callbacks_started, 0);
    (void)interlocked_exchange(&stress_callbacks_running, 0);

    THREAD_HANDLE churn_threads[STRESS_CHURN_THREAD_COUNT];
    for (uint32_t i = 0; i < STRESS_CHURN_THREAD_COUNT; i++)
    {
        ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&churn_threads[i], test_thread_func_churn_threads, NULL));
    }

    uint32_t init_failures = 0;
    uint32_t deinits_that_returned_with_a_callback_call_running = 0;

    // act
    for (uint32_t cycle = 0; cycle < STRESS_INIT_DEINIT_CYCLES; cycle++)
    {
        int32_t callbacks_started_before_init = interlocked_add(&stress_callbacks_started, 0);
        if (thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_stress) != 0)
        {
            init_failures++;
        }
        else
        {
            // deinit as soon as a callback call starts, so that deinit races with the call
            while (interlocked_add(&stress_callbacks_started, 0) == callbacks_started_before_init)
            {
                // spin
            }

            thread_notifications_lackey_dll_deinit_callback();

            if (interlocked_add(&stress_callbacks_running, 0) != 0)
            {
                deinits_that_returned_with_a_callback_call_running++;
            }
        }
    }

    (void)interlocked_exchange(&stress_stop_churn, 1);
    for (uint32_t i = 0; i < STRESS_CHURN_THREAD_COUNT; i++)
    {
        int dont_care;
        ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(churn_threads[i], &dont_care));
    }

    // assert
    ASSERT_ARE_EQUAL(uint32_t, 0, init_failures);
    ASSERT_ARE_EQUAL(int32_t, 0, interlocked_add(&stress_thread_create_failures, 0));
    ASSERT_ARE_EQUAL(uint32_t, 0, deinits_that_returned_with_a_callback_call_running);
}

END_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)
