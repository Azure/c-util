// Copyright (c) Microsoft. All rights reserved.
// Licensed under the MIT license.See LICENSE file in the project root for full license information.

#include "thread_notifications_lackey_dll_ut_pch.h"

#include "umock_c/umock_c_ENABLE_MOCKS.h" // ============================== ENABLE_MOCKS
#undef ENABLE_MOCKS_DECL
#include "umock_c/umock_c_prod.h"
MOCKABLE_FUNCTION(, BOOL, mocked_SwitchToThread);

MOCK_FUNCTION_WITH_CODE(, void, test_thread_notifications_callback_1, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, reason);
MOCK_FUNCTION_END()

MOCK_FUNCTION_WITH_CODE(, void, test_thread_notifications_callback_2, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, reason);
MOCK_FUNCTION_END()
#include "umock_c/umock_c_DISABLE_MOCKS.h" // ============================== DISABLE_MOCKS

static HMODULE test_module_handle = (HMODULE)0x42;

// hook_mocked_SwitchToThread ends a simulated thread notification call in progress (decrements this count) after it is called test_switch_to_thread_calls_until_call_ends times
static volatile_atomic int32_t* test_call_in_progress_count;
static uint32_t test_switch_to_thread_calls_until_call_ends;

MU_DEFINE_ENUM_STRINGS(UMOCK_C_ERROR_CODE, UMOCK_C_ERROR_CODE_VALUES)
IMPLEMENT_UMOCK_C_ENUM_TYPE(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON);

static void on_umock_c_error(UMOCK_C_ERROR_CODE error_code)
{
    ASSERT_FAIL("umock_c reported error :%" PRI_MU_ENUM "", MU_ENUM_VALUE(UMOCK_C_ERROR_CODE, error_code));
}

static BOOL hook_mocked_SwitchToThread(void)
{
    if (test_call_in_progress_count != NULL)
    {
        test_switch_to_thread_calls_until_call_ends--;
        if (test_switch_to_thread_calls_until_call_ends == 0)
        {
            (void)real_interlocked_decrement(test_call_in_progress_count);
            test_call_in_progress_count = NULL;
        }
    }
    return TRUE;
}

// Gets the address of the count of thread notification calls in progress by capturing what a DLL_THREAD_ATTACH call increments
static volatile_atomic int32_t* get_thread_notification_calls_in_progress_count(void)
{
    volatile_atomic int32_t* result = NULL;
    STRICT_EXPECTED_CALL(interlocked_increment(IGNORED_ARG))
        .CaptureArgumentValue_addend(&result);
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_ATTACH, NULL));
    ASSERT_IS_NOT_NULL(result);
    umock_c_reset_all_calls();
    return result;
}

static void setup_DllMain_thread_notification_expectations(volatile_atomic int32_t* calls_in_progress_count, bool callback_is_set, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason)
{
    STRICT_EXPECTED_CALL(interlocked_increment(calls_in_progress_count));
    STRICT_EXPECTED_CALL(interlocked_compare_exchange_pointer(IGNORED_ARG, NULL, NULL));
    if (callback_is_set)
    {
        STRICT_EXPECTED_CALL(test_thread_notifications_callback_1(reason));
    }
    STRICT_EXPECTED_CALL(interlocked_decrement(calls_in_progress_count));
}

BEGIN_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)

TEST_SUITE_INITIALIZE(suite_init)
{
    ASSERT_ARE_EQUAL(int, 0, umock_c_init(on_umock_c_error), "umock_c_init failed");
    ASSERT_ARE_EQUAL(int, 0, umocktypes_stdint_register_types(), "umocktypes_stdint_register_types failed");
    ASSERT_ARE_EQUAL(int, 0, umocktypes_windows_register_types(), "umocktypes_windows_register_types failed");

    REGISTER_TYPE(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON);

    REGISTER_INTERLOCKED_GLOBAL_MOCK_HOOK();
    REGISTER_GLOBAL_MOCK_HOOK(mocked_SwitchToThread, hook_mocked_SwitchToThread);
}

TEST_SUITE_CLEANUP(suite_cleanup)
{
    umock_c_deinit();
}

TEST_FUNCTION_INITIALIZE(method_init)
{
    umock_c_reset_all_calls();
    test_call_in_progress_count = NULL;
    test_switch_to_thread_calls_until_call_ends = 0;
}

TEST_FUNCTION_CLEANUP(method_cleanup)
{
    // end a simulated thread notification call that a failed test left in progress, so that later deinit calls do not wait for it
    if (test_call_in_progress_count != NULL)
    {
        (void)real_interlocked_decrement(test_call_in_progress_count);
        test_call_in_progress_count = NULL;
    }
}

/* thread_notifications_lackey_dll_init_callback */

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_001: [ If thread_notification_cb is NULL, thread_notifications_lackey_set_callback shall fail and return a non-zero value. ]*/
TEST_FUNCTION(thread_notifications_lackey_dll_init_callback_with_NULL_thread_notification_cb_fails)
{
    // arrange
    
    // act
    int result = thread_notifications_lackey_dll_init_callback(NULL);
    
    // assert
    ASSERT_ARE_NOT_EQUAL(int, 0, result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_002: [ Otherwise, thread_notifications_lackey_dll_init_callback shall initialize the callback maintained by the module with thread_notification_cb, succeed and return 0. ]*/
TEST_FUNCTION(thread_notifications_lackey_dll_init_callback_succeeds)
{
    // arrange
    STRICT_EXPECTED_CALL(interlocked_compare_exchange_pointer(IGNORED_ARG, (void*)test_thread_notifications_callback_1, NULL));

    // act
    int result = thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1);

    // assert
    ASSERT_ARE_EQUAL(int, 0, result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_003: [ If the callback was already initialized, thread_notifications_lackey_dll_init_callback shall fail and return a non-zero value. ] */
TEST_FUNCTION(thread_notifications_lackey_dll_init_callback_when_already_initialized_fails)
{
    // arrange
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    STRICT_EXPECTED_CALL(interlocked_compare_exchange_pointer(IGNORED_ARG, (void*)test_thread_notifications_callback_2, NULL));

    // act
    int result = thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_2);

    // assert
    ASSERT_ARE_NOT_EQUAL(int, 0, result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* thread_notifications_lackey_dll_deinit_callback */

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_004: [ thread_notifications_lackey_dll_deinit_callback shall set the callback maintained by the module to NULL. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_005: [ After setting the callback maintained by the module to NULL, thread_notifications_lackey_dll_deinit_callback shall call interlocked_add with 0 to read the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_009: [ If the count of thread notification calls in progress is 0, thread_notifications_lackey_dll_deinit_callback shall return. ]*/
TEST_FUNCTION(thread_notifications_lackey_dll_deinit_callback_clears_the_callback)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    STRICT_EXPECTED_CALL(interlocked_exchange_pointer(IGNORED_ARG, NULL));
    STRICT_EXPECTED_CALL(interlocked_add(calls_in_progress_count, 0));

    // act
    thread_notifications_lackey_dll_deinit_callback();

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_004: [ thread_notifications_lackey_dll_deinit_callback shall set the callback maintained by the module to NULL. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_005: [ After setting the callback maintained by the module to NULL, thread_notifications_lackey_dll_deinit_callback shall call interlocked_add with 0 to read the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_009: [ If the count of thread notification calls in progress is 0, thread_notifications_lackey_dll_deinit_callback shall return. ]*/
TEST_FUNCTION(thread_notifications_lackey_dll_deinit_callback_when_not_initialized_returns)
{
    // arrange
    STRICT_EXPECTED_CALL(interlocked_exchange_pointer(IGNORED_ARG, NULL));
    STRICT_EXPECTED_CALL(interlocked_add(IGNORED_ARG, 0));

    // act
    thread_notifications_lackey_dll_deinit_callback();

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_004: [ thread_notifications_lackey_dll_deinit_callback shall set the callback maintained by the module to NULL. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_005: [ After setting the callback maintained by the module to NULL, thread_notifications_lackey_dll_deinit_callback shall call interlocked_add with 0 to read the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_006: [ While the count of thread notification calls in progress is not 0: ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_007: [ thread_notifications_lackey_dll_deinit_callback shall call SwitchToThread to yield the processor. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_008: [ thread_notifications_lackey_dll_deinit_callback shall call interlocked_add with 0 to read the count of thread notification calls in progress again. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_009: [ If the count of thread notification calls in progress is 0, thread_notifications_lackey_dll_deinit_callback shall return. ]*/
TEST_FUNCTION(thread_notifications_lackey_dll_deinit_callback_waits_until_the_thread_notification_call_in_progress_ends)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));

    // simulate a DllMain call that has read the callback and is still calling it; it ends at the second SwitchToThread
    (void)real_interlocked_increment(calls_in_progress_count);
    test_call_in_progress_count = calls_in_progress_count;
    test_switch_to_thread_calls_until_call_ends = 2;
    umock_c_reset_all_calls();

    STRICT_EXPECTED_CALL(interlocked_exchange_pointer(IGNORED_ARG, NULL));
    STRICT_EXPECTED_CALL(interlocked_add(calls_in_progress_count, 0));
    STRICT_EXPECTED_CALL(mocked_SwitchToThread());
    STRICT_EXPECTED_CALL(interlocked_add(calls_in_progress_count, 0));
    STRICT_EXPECTED_CALL(mocked_SwitchToThread());
    STRICT_EXPECTED_CALL(interlocked_add(calls_in_progress_count, 0));

    // act
    thread_notifications_lackey_dll_deinit_callback();

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
    ASSERT_ARE_EQUAL(int32_t, 0, real_interlocked_add(calls_in_progress_count, 0));
}

/* DllMain */

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_005: [ If fdwReason is DLL_PROCESS_ATTACH: ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_007: [ DllMain shall return TRUE. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_PROCESS_ATTACH_returns_TRUE)
{
    // arrange

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_PROCESS_ATTACH, NULL);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_009: [ If fdwReason is DLL_PROCESS_DETACH: ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_010: [ DllMain shall return TRUE. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_PROCESS_DETACH_on_dynamic_unload_returns_TRUE)
{
    // arrange

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_PROCESS_DETACH, NULL);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_009: [ If fdwReason is DLL_PROCESS_DETACH: ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_010: [ DllMain shall return TRUE. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_PROCESS_DETACH_during_process_termination_returns_TRUE)
{
    // arrange
    int process_termination_context = 0;

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_PROCESS_DETACH, &process_termination_context);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_011: [ If fdwReason is DLL_THREAD_ATTACH: ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_001: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_002: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_012: [ DllMain shall return TRUE. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_ATTACH_with_no_callback_set_returns_TRUE)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    setup_DllMain_thread_notification_expectations(calls_in_progress_count, false, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH);

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_THREAD_ATTACH, NULL);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_001: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_013: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_002: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_ATTACH_with_callback_set_returns_calls_the_callback_and_returns_TRUE)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH);

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_THREAD_ATTACH, NULL);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    DllMain_under_test(test_module_handle, DLL_THREAD_DETACH, NULL);
    thread_notifications_lackey_dll_deinit_callback();
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_001: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_013: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_002: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_ATTACH_with_callback_set_returns_calls_the_callback_twice)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH);
    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH);

    // act
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_ATTACH, NULL));
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_ATTACH, NULL));

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_014: [ If fdwReason is DLL_THREAD_DETACH: ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_003: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_004: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
    /* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_015: [ DllMain shall return TRUE. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_DETACH_with_no_callback_set_returns_TRUE)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    setup_DllMain_thread_notification_expectations(calls_in_progress_count, false, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH);

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_THREAD_DETACH, NULL);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_003: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_016: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_004: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_DETACH_with_callback_set_returns_calls_the_callback_and_returns_TRUE)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH);

    // act
    BOOL result = DllMain_under_test(test_module_handle, DLL_THREAD_DETACH, NULL);

    // assert
    ASSERT_IS_TRUE(result);
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_003: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_016: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_004: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_DETACH_with_callback_set_returns_calls_the_callback_twice)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH);
    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH);

    // act
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_DETACH, NULL));
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_DETACH, NULL));

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_013: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH. ]*/
/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_016: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_DLL_THREAD_ATTACH_and_THREAD_DETACH_with_callback_set_returns_calls_the_callback)
{
    // arrange
    volatile_atomic int32_t* calls_in_progress_count = get_thread_notification_calls_in_progress_count();
    ASSERT_ARE_EQUAL(int, 0, thread_notifications_lackey_dll_init_callback(test_thread_notifications_callback_1));
    umock_c_reset_all_calls();

    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH);
    setup_DllMain_thread_notification_expectations(calls_in_progress_count, true, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH);

    // act
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_ATTACH, NULL));
    ASSERT_IS_TRUE(DllMain_under_test(test_module_handle, DLL_THREAD_DETACH, NULL));

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());

    // cleanup
    thread_notifications_lackey_dll_deinit_callback();
}

/* Tests_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_017: [ If fdwReason is any other value, DllMain shall terminate the process. ]*/
TEST_FUNCTION(thread_notifications_lackey_DllMain_with_an_unknown_value_terminates_the_process)
{
    // arrange
    STRICT_EXPECTED_CALL(ps_util_terminate_process());

    // act
    ASSERT_IS_FALSE(DllMain_under_test(test_module_handle, MU_DIFFERENT(DLL_THREAD_ATTACH, DLL_THREAD_DETACH, DLL_PROCESS_ATTACH, DLL_PROCESS_DETACH), NULL));

    // assert
    ASSERT_ARE_EQUAL(char_ptr, umock_c_get_expected_calls(), umock_c_get_actual_calls());
}

END_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)
