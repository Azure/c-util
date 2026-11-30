// Copyright (c) Microsoft. All rights reserved.
// Licensed under the MIT license.See LICENSE file in the project root for full license information.

#include "windows.h"

#include "macro_utils/macro_utils.h"

#include "c_pal/interlocked.h"
#include "c_pal/ps_util.h"

#include "thread_notifications_lackey_dll/thread_notifications_lackey_dll.h"

static volatile_atomic THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC notifications_cb = NULL;

/* DLL_THREAD_ATTACH/DLL_THREAD_DETACH calls that may still call the callback; thread_notifications_lackey_dll_deinit_callback waits for it to be 0 */
static volatile_atomic int32_t thread_notification_calls_in_progress = 0;

MU_DEFINE_ENUM_STRINGS(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_VALUES);

int thread_notifications_lackey_dll_init_callback(THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC thread_notifications_cb)
{
    int result;

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_001: [ If thread_notification_cb is NULL, thread_notifications_lackey_set_callback shall fail and return a non-zero value. ]*/
    if (thread_notifications_cb == NULL)
    {
        result = MU_FAILURE;
    }
    else
    {
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_002: [ Otherwise, thread_notifications_lackey_dll_init_callback shall initialize the callback maintained by the module with thread_notification_cb, succeed and return 0. ]*/
        THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC existing_callback = (THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC)interlocked_compare_exchange_pointer((void* volatile_atomic*) & notifications_cb, (void*)thread_notifications_cb, NULL);
        if (existing_callback != NULL)
        {
            /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_003: [ If the callback was already initialized, thread_notifications_lackey_dll_init_callback shall fail and return a non-zero value. ] */
            result = MU_FAILURE;
        }
        else
        {
            result = 0;
        }
    }

    return result;
}

void thread_notifications_lackey_dll_deinit_callback(void)
{
    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_004: [ thread_notifications_lackey_dll_deinit_callback shall set the callback maintained by the module to NULL. ]*/
    (void)interlocked_exchange_pointer((void* volatile_atomic*)&notifications_cb, NULL);

    /* DllMain increments the count before it reads the callback and all interlocked operations are full barriers,
    so a DllMain call either reads NULL or is counted in the value read below: once the count is 0, no call to the old callback is running.
    The wait cannot deadlock: DllMain holds the loader lock (which this thread does not need) and the callback does not wait for this thread.
    If this thread holds the loader lock (deinit called from another DLL's DllMain), no other thread can be in DllMain, so the count is 0.
    The wait is a yielding spin because wait_on_address and interlocked_hl would pull logging into this minimal DLL; it only spins while a notification races with deinit. */

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_005: [ After setting the callback maintained by the module to NULL, thread_notifications_lackey_dll_deinit_callback shall call interlocked_add with 0 to read the count of thread notification calls in progress. ]*/
    int32_t calls_in_progress = interlocked_add(&thread_notification_calls_in_progress, 0);

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_006: [ While the count of thread notification calls in progress is not 0: ]*/
    while (calls_in_progress != 0)
    {
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_007: [ thread_notifications_lackey_dll_deinit_callback shall call SwitchToThread to yield the processor. ]*/
        (void)SwitchToThread();

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_008: [ thread_notifications_lackey_dll_deinit_callback shall call interlocked_add with 0 to read the count of thread notification calls in progress again. ]*/
        calls_in_progress = interlocked_add(&thread_notification_calls_in_progress, 0);
    }

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_009: [ If the count of thread notification calls in progress is 0, thread_notifications_lackey_dll_deinit_callback shall return. ]*/
}

BOOL WINAPI DllMain(
    HINSTANCE hinstDLL,  // handle to DLL module
    DWORD fdwReason,     // reason for calling function
    LPVOID lpvReserved)  // reserved
{
    BOOL result = FALSE;

    (void)hinstDLL;
    (void)lpvReserved;

    /* DllMain runs under the loader lock and, at process exit, after other DLLs may already have detached.
    It therefore does no initialization or cleanup, only forwards thread notifications. */
    switch (fdwReason)
    {
    default:
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_017: [ If fdwReason is any other value, DllMain shall terminate the process. ]*/
        ps_util_terminate_process();
        break;

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_005: [ If fdwReason is DLL_PROCESS_ATTACH: ]*/
    case DLL_PROCESS_ATTACH:
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_007: [ DllMain shall return TRUE. ]*/
        result = TRUE;
        break;

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_011: [ If fdwReason is DLL_THREAD_ATTACH: ]*/
    case DLL_THREAD_ATTACH:
    {
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_001: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
        (void)interlocked_increment(&thread_notification_calls_in_progress);

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_013: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH. ]*/
        THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC existing_callback = (THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC)interlocked_compare_exchange_pointer((void* volatile_atomic*) & notifications_cb, NULL, NULL);
        if (existing_callback != NULL)
        {
            existing_callback(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH);
        }

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_002: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
        (void)interlocked_decrement(&thread_notification_calls_in_progress);

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_012: [ DllMain shall return TRUE. ]*/
        result = TRUE;
        break;
    }

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_014: [ If fdwReason is DLL_THREAD_DETACH: ]*/
    case DLL_THREAD_DETACH:
    {
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_003: [ Before reading the callback maintained by the module, DllMain shall call interlocked_increment to increment the count of thread notification calls in progress. ]*/
        (void)interlocked_increment(&thread_notification_calls_in_progress);

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_016: [ If a callback was passed by the user through a thread_notifications_lackey_dll_init_callback call, the callback shall be called with THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH. ]*/
        THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC existing_callback = (THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC)interlocked_compare_exchange_pointer((void* volatile_atomic*) & notifications_cb, NULL, NULL);
        if (existing_callback != NULL)
        {
            existing_callback(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH);
        }

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_004: [ After the callback returns, or if no callback was set, DllMain shall call interlocked_decrement to decrement the count of thread notification calls in progress. ]*/
        (void)interlocked_decrement(&thread_notification_calls_in_progress);

        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_015: [ DllMain shall return TRUE. ]*/
        result = TRUE;
        break;
    }

    /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_009: [ If fdwReason is DLL_PROCESS_DETACH: ]*/
    case DLL_PROCESS_DETACH:
        /* Codes_SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_010: [ DllMain shall return TRUE. ]*/
        result = TRUE;
        break;
    }

    return result;
}
