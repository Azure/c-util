// Copyright (c) Microsoft. All rights reserved.

#include "watchdog_critical_ut_pch.h"

static void* test_callback_context = (void*)0x100A;
static const TIMER_HANDLE test_timer = (TIMER_HANDLE)0x100B;

MU_DEFINE_ENUM_STRINGS(UMOCK_C_ERROR_CODE, UMOCK_C_ERROR_CODE_VALUES)
IMPLEMENT_UMOCK_C_ENUM_TYPE(THREADAPI_RESULT, THREADAPI_RESULT_VALUES);

static void on_umock_c_error(UMOCK_C_ERROR_CODE error_code)
{
    ASSERT_FAIL("umock_c reported error :%" PRI_MU_ENUM "", MU_ENUM_VALUE(UMOCK_C_ERROR_CODE, error_code));
}

MOCK_FUNCTION_WITH_CODE(, void, test_callback, void*, context, const char*, message)
MOCK_FUNCTION_END();

static WATCHDOG_CRITICAL_HANDLE create_test_watchdog(void)
{
    THREAD_HANDLE worker = (THREAD_HANDLE)0x100D;
    STRICT_EXPECTED_CALL(malloc(IGNORED_ARG));
    STRICT_EXPECTED_CALL(timer_create_new());
    STRICT_EXPECTED_CALL(THANDLE_INITIALIZE(RC_STRING)(IGNORED_ARG, NULL));
    STRICT_EXPECTED_CALL(interlocked_exchange_64(IGNORED_ARG, IGNORED_ARG));
    STRICT_EXPECTED_CALL(interlocked_exchange(IGNORED_ARG, 0));
    STRICT_EXPECTED_CALL(interlocked_exchange(IGNORED_ARG, 0));
    STRICT_EXPECTED_CALL(ThreadAPI_Create(IGNORED_ARG, IGNORED_ARG, IGNORED_ARG))
        .CopyOutArgumentBuffer_threadHandle(&worker, sizeof(worker));
    STRICT_EXPECTED_CALL(InterlockedHL_WaitForValue(IGNORED_ARG, 1, UINT32_MAX));
    WATCHDOG_CRITICAL_HANDLE result = watchdog_critical_create(NULL, test_callback, test_callback_context);
    ASSERT_IS_NOT_NULL(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
    umock_c_reset_all_calls();
    return result;
}

static void expect_deadline_update(void)
{
    STRICT_EXPECTED_CALL(interlocked_add_64(IGNORED_ARG, 0));
    STRICT_EXPECTED_CALL(interlocked_compare_exchange_64(IGNORED_ARG, IGNORED_ARG, IGNORED_ARG));
    STRICT_EXPECTED_CALL(interlocked_exchange(IGNORED_ARG, 1));
    STRICT_EXPECTED_CALL(wake_by_address_single(IGNORED_ARG));
}

BEGIN_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)

TEST_SUITE_INITIALIZE(suite_init)
{
    ASSERT_ARE_EQUAL(int, 0, real_gballoc_hl_init(NULL, NULL));
    ASSERT_ARE_EQUAL(int, 0, umock_c_init(on_umock_c_error));
    ASSERT_ARE_EQUAL(int, 0, umocktypes_charptr_register_types());
    ASSERT_ARE_EQUAL(int, 0, umocktypes_stdint_register_types());

    REGISTER_UMOCK_ALIAS_TYPE(THREAD_HANDLE, void*);
    REGISTER_UMOCK_ALIAS_TYPE(THREAD_START_FUNC, void*);
    REGISTER_UMOCK_ALIAS_TYPE(TIMER_HANDLE, void*);
    REGISTER_UMOCK_ALIAS_TYPE(THANDLE(RC_STRING), void*);
    REGISTER_TYPE(THREADAPI_RESULT, THREADAPI_RESULT);

    REGISTER_GBALLOC_HL_GLOBAL_MOCK_HOOK();
    REGISTER_INTERLOCKED_GLOBAL_MOCK_HOOK();
    REGISTER_RC_STRING_GLOBAL_MOCK_HOOKS();
    REGISTER_GLOBAL_MOCK_RETURNS(ThreadAPI_Create, THREADAPI_OK, THREADAPI_ERROR);
    REGISTER_GLOBAL_MOCK_RETURNS(ThreadAPI_Join, THREADAPI_OK, THREADAPI_ERROR);
    REGISTER_GLOBAL_MOCK_RETURNS(InterlockedHL_WaitForValue, INTERLOCKED_HL_OK, INTERLOCKED_HL_ERROR);
    REGISTER_GLOBAL_MOCK_RETURNS(timer_create_new, test_timer, NULL);
    REGISTER_GLOBAL_MOCK_RETURNS(timer_get_elapsed_ms_no_log, 42.0, -1.0);
}

TEST_SUITE_CLEANUP(suite_cleanup)
{
    umock_c_deinit();
    real_gballoc_hl_deinit();
}

TEST_FUNCTION_INITIALIZE(method_init)
{
    umock_c_reset_all_calls();
}

/* watchdog_critical_create */

/*Tests_SRS_WATCHDOG_CRITICAL_88_001: [ If callback is NULL, watchdog_critical_create shall fail and return NULL. ]*/
TEST_FUNCTION(watchdog_critical_create_with_NULL_callback_fails)
{
    // arrange

    // act
    WATCHDOG_CRITICAL_HANDLE watchdog = watchdog_critical_create(NULL, NULL, NULL);

    // assert
    ASSERT_IS_NULL(watchdog);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/*Tests_SRS_WATCHDOG_CRITICAL_88_003: [ On failure, watchdog_critical_create shall release any resources it acquired and return NULL. ]*/
TEST_FUNCTION(watchdog_critical_create_releases_resources_if_timer_creation_fails)
{
    // arrange
    STRICT_EXPECTED_CALL(malloc(IGNORED_ARG));
    STRICT_EXPECTED_CALL(timer_create_new()).SetReturn(NULL);
    STRICT_EXPECTED_CALL(free(IGNORED_ARG));

    // act
    WATCHDOG_CRITICAL_HANDLE watchdog = watchdog_critical_create(NULL, test_callback, test_callback_context);

    // assert
    ASSERT_IS_NULL(watchdog);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/*Tests_SRS_WATCHDOG_CRITICAL_88_003: [ On failure, watchdog_critical_create shall release any resources it acquired and return NULL. ]*/
TEST_FUNCTION(watchdog_critical_create_releases_resources_if_thread_creation_fails)
{
    // arrange
    THANDLE(real_RC_STRING) message = real_rc_string_create("critical watchdog");
    ASSERT_IS_NOT_NULL(message);
    STRICT_EXPECTED_CALL(malloc(IGNORED_ARG));
    STRICT_EXPECTED_CALL(timer_create_new());
    STRICT_EXPECTED_CALL(THANDLE_INITIALIZE(RC_STRING)(IGNORED_ARG, message));
    STRICT_EXPECTED_CALL(interlocked_exchange_64(IGNORED_ARG, IGNORED_ARG));
    STRICT_EXPECTED_CALL(interlocked_exchange(IGNORED_ARG, 0));
    STRICT_EXPECTED_CALL(interlocked_exchange(IGNORED_ARG, 0));
    STRICT_EXPECTED_CALL(ThreadAPI_Create(IGNORED_ARG, IGNORED_ARG, IGNORED_ARG)).SetReturn(THREADAPI_ERROR);
    STRICT_EXPECTED_CALL(THANDLE_ASSIGN(RC_STRING)(IGNORED_ARG, NULL));
    STRICT_EXPECTED_CALL(timer_destroy(test_timer));
    STRICT_EXPECTED_CALL(free(IGNORED_ARG));

    // act
    WATCHDOG_CRITICAL_HANDLE watchdog = watchdog_critical_create(message, test_callback, test_callback_context);

    // assert
    ASSERT_IS_NULL(watchdog);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    THANDLE_ASSIGN(real_RC_STRING)(&message, NULL);
}

/* watchdog_critical_arm and watchdog_critical_disarm */

/*Tests_SRS_WATCHDOG_CRITICAL_88_010: [ If watchdog is NULL, watchdog_critical_arm and watchdog_critical_disarm shall return a nonzero value without logging. ]*/
TEST_FUNCTION(watchdog_critical_arm_and_disarm_with_NULL_fail)
{
    // arrange

    // act
    int arm_result = watchdog_critical_arm(NULL, 100);
    int disarm_result = watchdog_critical_disarm(NULL);

    // assert
    ASSERT_ARE_NOT_EQUAL(int, 0, arm_result);
    ASSERT_ARE_NOT_EQUAL(int, 0, disarm_result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/*Tests_SRS_WATCHDOG_CRITICAL_88_008: [ Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. ]*/
TEST_FUNCTION(watchdog_critical_arm_rearm_and_disarm_only_update_the_existing_worker)
{
    // arrange
    WATCHDOG_CRITICAL_HANDLE watchdog = create_test_watchdog();
    STRICT_EXPECTED_CALL(timer_get_elapsed_ms_no_log(test_timer));
    expect_deadline_update();
    STRICT_EXPECTED_CALL(timer_get_elapsed_ms_no_log(test_timer));
    expect_deadline_update();
    expect_deadline_update();

    // act
    int arm_result = watchdog_critical_arm(watchdog, 100);
    int rearm_result = watchdog_critical_arm(watchdog, 200);
    int disarm_result = watchdog_critical_disarm(watchdog);

    // assert
    ASSERT_ARE_EQUAL(int, 0, arm_result);
    ASSERT_ARE_EQUAL(int, 0, rearm_result);
    ASSERT_ARE_EQUAL(int, 0, disarm_result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    watchdog_critical_destroy(watchdog);
}

/*Tests_SRS_WATCHDOG_CRITICAL_88_011: [ If the monotonic clock cannot be read, watchdog_critical_arm shall return a nonzero value without changing the pending deadline or logging. ]*/
TEST_FUNCTION(watchdog_critical_arm_leaves_the_existing_deadline_when_the_clock_fails)
{
    // arrange
    WATCHDOG_CRITICAL_HANDLE watchdog = create_test_watchdog();
    STRICT_EXPECTED_CALL(timer_get_elapsed_ms_no_log(test_timer));
    expect_deadline_update();
    ASSERT_ARE_EQUAL(int, 0, watchdog_critical_arm(watchdog, 100));
    umock_c_reset_all_calls();
    STRICT_EXPECTED_CALL(timer_get_elapsed_ms_no_log(test_timer)).SetReturn(-1.0);

    // act
    int result = watchdog_critical_arm(watchdog, 200);

    // assert
    ASSERT_ARE_NOT_EQUAL(int, 0, result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    watchdog_critical_destroy(watchdog);
}

END_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)
