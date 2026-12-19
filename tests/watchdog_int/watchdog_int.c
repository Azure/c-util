// Copyright (c) Microsoft. All rights reserved.


#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>


#include "macro_utils/macro_utils.h"

#include "testrunnerswitcher.h"

#include "c_logging/logger.h"

#include "c_pal/execution_engine.h"
#include "c_pal/gballoc_hl.h"
#include "c_pal/gballoc_hl_redirect.h"
#include "c_pal/interlocked.h"
#include "c_pal/sync.h"
#include "c_pal/threadapi.h"
#include "c_pal/interlocked_hl.h"
#include "c_util/rc_string.h"
#include "c_pal/thandle.h"

#include "c_util/watchdog.h"
#include "c_util/watchdog_threadpool.h"

TEST_DEFINE_ENUM_TYPE(THREADAPI_RESULT, THREADAPI_RESULT_VALUES);
TEST_DEFINE_ENUM_TYPE(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_RESULT_VALUES);

typedef struct TEST_TASK_CONTEXT_TAG
{
    volatile_atomic int32_t can_complete;
    volatile_atomic int32_t done;
} TEST_TASK_CONTEXT;

static int test_task_thread(void* context)
{
    LogInfo("begin \"long running\" task...");
    TEST_TASK_CONTEXT* task_context = context;
    (void)InterlockedHL_WaitForValue(&task_context->can_complete, 1, UINT32_MAX);

    LogInfo("...complete \"long running\" task");

    (void)interlocked_exchange(&task_context->done, 1);
    wake_by_address_single(&task_context->done);

    return 0;
}

typedef struct WATCHDOG_CONTEXT_TAG
{
    volatile_atomic int32_t count;
} WATCHDOG_CONTEXT;
static WATCHDOG_CONTEXT g_watchdog;

static void test_watchdog_handler(void* context, const char* message)
{
    LogInfo("Watchdog fired!!! (message=%s)", message);
    WATCHDOG_CONTEXT* watchdog_context = context;
    (void)interlocked_increment(&watchdog_context->count);
}

typedef struct TEST_WATCHDOG_EVENTS_TAG
{
    WATCHDOG_HANDLE watchdog;
    volatile_atomic int32_t completion_count;
} TEST_WATCHDOG_EVENTS;

static int test_watchdog_reset_thread(void* context)
{
    LogInfo("begin watchdog reset thread");
    ASSERT_IS_NOT_NULL(context);
    TEST_WATCHDOG_EVENTS* watchdog_events = context;
    watchdog_reset(watchdog_events->watchdog);
    (void)interlocked_increment(&watchdog_events->completion_count);
    return 0;
}

typedef struct CRITICAL_WATCHDOG_CONTEXT_TAG
{
    volatile_atomic int32_t count;
    const char* expected_message;
    bool message_matches;
} CRITICAL_WATCHDOG_CONTEXT;

static void test_critical_watchdog_handler(void* context, const char* message)
{
    CRITICAL_WATCHDOG_CONTEXT* watchdog_context = context;
    watchdog_context->message_matches = strcmp(message, watchdog_context->expected_message) == 0;
    (void)interlocked_increment(&watchdog_context->count);
    wake_by_address_single(&watchdog_context->count);
}

typedef struct BLOCKING_WATCHDOG_CONTEXT_TAG
{
    volatile_atomic int32_t entered;
    volatile_atomic int32_t can_return;
    volatile_atomic int32_t returned;
} BLOCKING_WATCHDOG_CONTEXT;

static void test_blocking_watchdog_handler(void* context, const char* message)
{
    (void)message;
    BLOCKING_WATCHDOG_CONTEXT* watchdog_context = context;
    (void)interlocked_increment(&watchdog_context->entered);
    wake_by_address_single(&watchdog_context->entered);
    (void)InterlockedHL_WaitForValue(&watchdog_context->can_return, 1, 10000);
    (void)interlocked_exchange(&watchdog_context->returned, 1);
}

typedef struct CRITICAL_WATCHDOG_DESTROY_CONTEXT_TAG
{
    WATCHDOG_CRITICAL_HANDLE watchdog;
    volatile_atomic int32_t started;
    volatile_atomic int32_t done;
} CRITICAL_WATCHDOG_DESTROY_CONTEXT;

static int test_critical_watchdog_destroy_thread(void* context)
{
    CRITICAL_WATCHDOG_DESTROY_CONTEXT* destroy_context = context;
    (void)interlocked_exchange(&destroy_context->started, 1);
    wake_by_address_single(&destroy_context->started);
    watchdog_critical_destroy(destroy_context->watchdog);
    (void)interlocked_exchange(&destroy_context->done, 1);
    wake_by_address_single(&destroy_context->done);
    return 0;
}

BEGIN_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)

TEST_SUITE_INITIALIZE(suite_init)
{
    ASSERT_ARE_EQUAL(int, 0, gballoc_hl_init(NULL, NULL));
}

TEST_SUITE_CLEANUP(suite_cleanup)
{
    gballoc_hl_deinit();
}

TEST_FUNCTION_INITIALIZE(method_init)
{
    (void)interlocked_exchange(&g_watchdog.count, 0);
    ASSERT_ARE_EQUAL(int, 0, watchdog_threadpool_init());
}

TEST_FUNCTION_CLEANUP(method_cleanup)
{
    watchdog_threadpool_deinit();
}

TEST_FUNCTION(when_something_completes_watchdog_does_not_fire)
{
    // arrange
    THREAD_HANDLE work_thread;
    TEST_TASK_CONTEXT task_context;
    (void)interlocked_exchange(&task_context.can_complete, 0);
    (void)interlocked_exchange(&task_context.done, 0);

    LogInfo("Begin watchdog");
    THANDLE(RC_STRING) message = rc_string_create("test watchdog should never fire");
    THANDLE(THREADPOOL) threadpool = watchdog_threadpool_get();
    ASSERT_IS_NOT_NULL(threadpool);
    WATCHDOG_HANDLE watchdog = watchdog_start(threadpool, 5000, message, test_watchdog_handler, &g_watchdog);

    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&work_thread, test_task_thread, &task_context));

    // act
    ThreadAPI_Sleep(1000);
    (void)interlocked_exchange(&task_context.can_complete, 1);
    wake_by_address_single(&task_context.can_complete);

    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&task_context.done, 1, 10000));
    watchdog_stop(watchdog);
    LogInfo("Stopped watchdog");

    // assert
    ASSERT_ARE_EQUAL(int32_t, 0, interlocked_add(&g_watchdog.count, 0));

    // cleanup
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(work_thread, NULL));
    THANDLE_ASSIGN(RC_STRING)(&message, NULL);
    THANDLE_ASSIGN(THREADPOOL)(&threadpool, NULL);
}

TEST_FUNCTION(when_something_completes_watchdog_does_not_fire_in_loop_with_reset)
{
    // arrange
    THREAD_HANDLE work_thread[4];
    TEST_TASK_CONTEXT task_context;
    (void)interlocked_exchange(&task_context.can_complete, 0);
    (void)interlocked_exchange(&task_context.done, 0);

    LogInfo("Begin watchdog");
    THANDLE(RC_STRING) message = rc_string_create("test watchdog should never fire");
    THANDLE(THREADPOOL) threadpool = watchdog_threadpool_get();
    ASSERT_IS_NOT_NULL(threadpool);
    WATCHDOG_HANDLE watchdog = watchdog_start(threadpool, 5000, message, test_watchdog_handler, &g_watchdog);

    for (uint32_t i = 0; i < 4; ++i)
    {
        ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&work_thread[i], test_task_thread, &task_context));

        // act
        ThreadAPI_Sleep(1000);
        (void)interlocked_exchange(&task_context.can_complete, 1);
        wake_by_address_single(&task_context.can_complete);

        ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&task_context.done, 1, 10000));
        watchdog_reset(watchdog);
        LogInfo("Reset watchdog");
    }

    watchdog_stop(watchdog);
    LogInfo("Stopped watchdog");

    // assert
    ASSERT_ARE_EQUAL(int32_t, 0, interlocked_add(&g_watchdog.count, 0));

    // cleanup
    for (uint32_t i = 0; i < 4; ++i)
    {
        ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(work_thread[i], NULL));
    }
    THANDLE_ASSIGN(RC_STRING)(&message, NULL);
    THANDLE_ASSIGN(THREADPOOL)(&threadpool, NULL);
}

TEST_FUNCTION(when_something_takes_too_long_watchdog_fires_exactly_once)
{
    // arrange
    THREAD_HANDLE work_thread;
    TEST_TASK_CONTEXT task_context;
    (void)interlocked_exchange(&task_context.can_complete, 0);
    (void)interlocked_exchange(&task_context.done, 0);

    LogInfo("Begin watchdog");
    THANDLE(RC_STRING) message = rc_string_create("test watchdog is expected");
    THANDLE(THREADPOOL) threadpool = watchdog_threadpool_get();
    ASSERT_IS_NOT_NULL(threadpool);
    WATCHDOG_HANDLE watchdog = watchdog_start(threadpool, 100, message, test_watchdog_handler, &g_watchdog);

    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&work_thread, test_task_thread, &task_context));

    // act
    ThreadAPI_Sleep(3000);
    (void)interlocked_exchange(&task_context.can_complete, 1);
    wake_by_address_single(&task_context.can_complete);

    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&task_context.done, 1, 10000));

    watchdog_stop(watchdog);
    LogInfo("Stopped watchdog");

    // assert
    ASSERT_ARE_EQUAL(int32_t, 1, interlocked_add(&g_watchdog.count, 0));

    // cleanup
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(work_thread, NULL));
    THANDLE_ASSIGN(RC_STRING)(&message, NULL);
    THANDLE_ASSIGN(THREADPOOL)(&threadpool, NULL);
}

TEST_FUNCTION(when_something_takes_too_long_watchdog_fires_exactly_once_after_reset)
{
    // arrange
    THREAD_HANDLE work_thread;
    TEST_TASK_CONTEXT task_context;
    (void)interlocked_exchange(&task_context.can_complete, 0);
    (void)interlocked_exchange(&task_context.done, 0);

    LogInfo("Begin watchdog");
    THANDLE(RC_STRING) message = rc_string_create("test watchdog is expected");
    THANDLE(THREADPOOL) threadpool = watchdog_threadpool_get();
    ASSERT_IS_NOT_NULL(threadpool);

    WATCHDOG_HANDLE watchdog = watchdog_start(threadpool, 3000, message, test_watchdog_handler, &g_watchdog);

    ThreadAPI_Sleep(50);
    watchdog_reset(watchdog);

    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&work_thread, test_task_thread, &task_context));

    // act
    ThreadAPI_Sleep(5000);
    (void)interlocked_exchange(&task_context.can_complete, 1);
    wake_by_address_single(&task_context.can_complete);

    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&task_context.done, 1, 10000));
    watchdog_stop(watchdog);
    LogInfo("Stopped watchdog");

    // assert
    ASSERT_ARE_EQUAL(int32_t, 1, interlocked_add(&g_watchdog.count, 0));

    // cleanup
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(work_thread, NULL));
    THANDLE_ASSIGN(RC_STRING)(&message, NULL);
    THANDLE_ASSIGN(THREADPOOL)(&threadpool, NULL);
}

TEST_FUNCTION(can_run_watchdog_reset_concurrently)
{
    // arrange
    THREAD_HANDLE reset_thread[2];

    TEST_WATCHDOG_EVENTS watchdog_event;
    (void)interlocked_exchange(&watchdog_event.completion_count, 0);

    LogInfo("Begin watchdog");
    THANDLE(RC_STRING) message = rc_string_create("test watchdog is expected after dueling resets");
    THANDLE(THREADPOOL) threadpool = watchdog_threadpool_get();
    ASSERT_IS_NOT_NULL(threadpool);

    WATCHDOG_HANDLE watchdog = watchdog_start(threadpool, 500, message, test_watchdog_handler, &g_watchdog);
    watchdog_event.watchdog = watchdog;

    // act 
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&reset_thread[0], test_watchdog_reset_thread, &watchdog_event));
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&reset_thread[1], test_watchdog_reset_thread, &watchdog_event));

    // wait long enough to allow expiration after reset.
    ThreadAPI_Sleep(1000);

    // assert
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&watchdog_event.completion_count, 2, 500));
    ASSERT_ARE_EQUAL(int32_t, 1, interlocked_add(&g_watchdog.count, 0));

    // cleanup
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(reset_thread[0], NULL));
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(reset_thread[1], NULL));
    watchdog_stop(watchdog);
    THANDLE_ASSIGN(RC_STRING)(&message, NULL);
    THANDLE_ASSIGN(THREADPOOL)(&threadpool, NULL);
}

/*Tests_SRS_WATCHDOG_88_002: [ watchdog_critical_create shall retain the message, store the callback and context, and return a dormant watchdog with a started worker. ]*/
/*Tests_SRS_WATCHDOG_88_004: [ watchdog_critical_arm shall replace any pending deadline with a new one based on timeout_ms. ]*/
/*Tests_SRS_WATCHDOG_88_005: [ watchdog_critical_disarm shall cancel a pending deadline that the worker has not yet claimed. ]*/
/*Tests_SRS_WATCHDOG_88_006: [ The worker shall claim an expired deadline at most once and invoke the callback with the stored context and message. ]*/
TEST_FUNCTION(critical_watchdog_stays_dormant_until_armed_and_only_fires_for_the_latest_deadline)
{
    // arrange
    CRITICAL_WATCHDOG_CONTEXT context = { 0, "critical watchdog", false };
    THANDLE(RC_STRING) message = rc_string_create(context.expected_message);
    ASSERT_IS_NOT_NULL(message);
    WATCHDOG_CRITICAL_HANDLE watchdog = watchdog_critical_create(message, test_critical_watchdog_handler, &context);
    ASSERT_IS_NOT_NULL(watchdog);
    THANDLE_ASSIGN(RC_STRING)(&message, NULL);

    // act and assert
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_TIMEOUT, InterlockedHL_WaitForValue(&context.count, 1, 50));
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 300));
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_disarm(watchdog));
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_TIMEOUT, InterlockedHL_WaitForValue(&context.count, 1, 450));

    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 300));
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 10000));
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_TIMEOUT, InterlockedHL_WaitForValue(&context.count, 1, 450));
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 0));
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&context.count, 1, 5000));
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_TIMEOUT, InterlockedHL_WaitForValue(&context.count, 2, 100));

    // cleanup
    watchdog_critical_destroy(watchdog);
    ASSERT_IS_TRUE(context.message_matches);
    ASSERT_ARE_EQUAL(int32_t, 1, interlocked_add(&context.count, 0));
}

/*Tests_SRS_WATCHDOG_88_007: [ The critical watchdog worker shall be dedicated to the watchdog and independent of ordinary watchdog callbacks. ]*/
TEST_FUNCTION(critical_watchdog_expires_while_an_ordinary_watchdog_occupies_its_only_worker)
{
    // arrange
    EXECUTION_ENGINE_PARAMETERS parameters = { 1, 1 };
    EXECUTION_ENGINE_HANDLE execution_engine = execution_engine_create(&parameters);
    ASSERT_IS_NOT_NULL(execution_engine);
    THANDLE(THREADPOOL) threadpool = threadpool_create(execution_engine);
    ASSERT_IS_NOT_NULL(threadpool);
    BLOCKING_WATCHDOG_CONTEXT ordinary_context = { 0 };
    CRITICAL_WATCHDOG_CONTEXT critical_context = { 0, "", false };
    WATCHDOG_CRITICAL_HANDLE critical_watchdog = watchdog_critical_create(NULL, test_critical_watchdog_handler, &critical_context);
    ASSERT_IS_NOT_NULL(critical_watchdog);
    WATCHDOG_HANDLE ordinary_watchdog = watchdog_start(threadpool, 1, NULL, test_blocking_watchdog_handler, &ordinary_context);
    ASSERT_IS_NOT_NULL(ordinary_watchdog);
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&ordinary_context.entered, 1, 5000));

    // act
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(critical_watchdog, 10));
    INTERLOCKED_HL_RESULT critical_expiry = InterlockedHL_WaitForValue(&critical_context.count, 1, 5000);
    int32_t ordinary_returned = interlocked_add(&ordinary_context.returned, 0);

    // cleanup
    (void)interlocked_exchange(&ordinary_context.can_return, 1);
    wake_by_address_single(&ordinary_context.can_return);
    watchdog_stop(ordinary_watchdog);
    watchdog_critical_destroy(critical_watchdog);
    THANDLE_ASSIGN(THREADPOOL)(&threadpool, NULL);
    execution_engine_dec_ref(execution_engine);

    // assert
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, critical_expiry);
    ASSERT_ARE_EQUAL(int32_t, 0, ordinary_returned);
    ASSERT_IS_TRUE(critical_context.message_matches);
}

/*Tests_SRS_WATCHDOG_88_009: [ watchdog_critical_destroy shall cancel pending expiry and wait for the worker to exit before releasing the watchdog. ]*/
TEST_FUNCTION(critical_watchdog_destroy_waits_for_a_claimed_callback_and_cancels_the_pending_deadline)
{
    // arrange
    BLOCKING_WATCHDOG_CONTEXT context = { 0 };
    WATCHDOG_CRITICAL_HANDLE watchdog = watchdog_critical_create(NULL, test_blocking_watchdog_handler, &context);
    ASSERT_IS_NOT_NULL(watchdog);
    CRITICAL_WATCHDOG_DESTROY_CONTEXT destroy_context = { watchdog, 0, 0 };
    THREAD_HANDLE destroy_thread;
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 0));
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&context.entered, 1, 5000));
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 0));

    // act
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Create(&destroy_thread, test_critical_watchdog_destroy_thread, &destroy_context));
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_OK, InterlockedHL_WaitForValue(&destroy_context.started, 1, 5000));
    INTERLOCKED_HL_RESULT destroy_while_blocked = InterlockedHL_WaitForValue(&destroy_context.done, 1, 200);
    (void)interlocked_exchange(&context.can_return, 1);
    wake_by_address_single(&context.can_return);
    ASSERT_ARE_EQUAL(THREADAPI_RESULT, THREADAPI_OK, ThreadAPI_Join(destroy_thread, NULL));

    // assert
    ASSERT_ARE_EQUAL(INTERLOCKED_HL_RESULT, INTERLOCKED_HL_TIMEOUT, destroy_while_blocked);
    ASSERT_ARE_EQUAL(int32_t, 1, interlocked_add(&context.returned, 0));
    ASSERT_ARE_EQUAL(int32_t, 1, interlocked_add(&context.entered, 0));
}

END_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)
