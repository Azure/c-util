# `thread_notifications_lackey_dll` requirements

## Overview

`thread_notifications_lackey_dll` is module that implements `DllMain` in order to hook thread attach/detach notifications.

It is named "lackey" because that is what our friend Raymond called it :-).

Its goal is to abstract the implementation of a Dll in order to be able to hook DLL thread attach/detach notifications (`DllMain` is not accesible in executables).

Only one callback with no context is supported. If multiple consumers of callbacks are needed, that functionality would be the responsibility of a separate unit that could demux the callbacks and have contexts stored.

## References

[https://learn.microsoft.com/en-us/windows/win32/dlls/dllmain](https://learn.microsoft.com/en-us/windows/win32/dlls/dllmain)

[Fibers aren’t useful for much any more; there’s just one corner of it that remains useful for a reason unrelated to](https://devblogs.microsoft.com/oldnewthing/20191011-00/?p=102989)

## Exposed API

```c
#define THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_VALUES \
    THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH, \
    THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH

MU_DEFINE_ENUM(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON, THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_VALUES)

typedef void (*THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC)(THREAD_NOTIFICATIONS_LACKEY_DLL_REASON reason);

MOCKABLE_FUNCTION(, int, thread_notifications_lackey_dll_init_callback, THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC, thread_notification_cb);
MOCKABLE_FUNCTION(, void, thread_notifications_lackey_dll_deinit_callback);

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved);
```

### thread_notifications_lackey_dll_init_callback

```c
MOCKABLE_FUNCTION(, int, thread_notifications_lackey_dll_init_callback, THREAD_NOTIFICATIONS_LACKEY_DLL_CALLBACK_FUNC, thread_notification_cb, void*, context);
```

`thread_notifications_lackey_set_callback` initializes the callback that is to be called whenever a thread attach/detach event happens.

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_001: [** If `thread_notification_cb` is `NULL`, `thread_notifications_lackey_set_callback` shall fail and return a non-zero value. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_003: [** If the callback was already initialized, `thread_notifications_lackey_dll_init_callback` shall fail and return a non-zero value. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_002: [** Otherwise, `thread_notifications_lackey_dll_init_callback` shall initialize the callback maintained by the module with `thread_notification_cb`, succeed and return 0. **]**

### thread_notifications_lackey_dll_deinit_callback

```c
MOCKABLE_FUNCTION(, void, thread_notifications_lackey_dll_deinit_callback);
```

`thread_notifications_lackey_dll_deinit_callback` clears the thread notifications callback and waits until no `DllMain` thread notification call that could have read the callback is still in progress. After it returns, the callback is not running and is not called anymore, so the user can release anything that the callback uses.

`DllMain` increments a count of thread notification calls in progress before it reads the callback and decrements it after the callback returns. `thread_notifications_lackey_dll_deinit_callback` sets the callback to `NULL` and then waits for the count to be 0. All of these are `interlocked` operations, which are full barriers, so a `DllMain` call either reads the `NULL` callback or has already incremented the count when `thread_notifications_lackey_dll_deinit_callback` reads it. The count also includes `DllMain` calls that read the `NULL` callback; these end without calling anything.

The wait is a yielding spin (`SwitchToThread`) because `wait_on_address` and `interlocked_hl` would pull logging into the DLL. It only spins while thread attach/detach notifications that race with `thread_notifications_lackey_dll_deinit_callback` are in progress.

The wait cannot deadlock, because:

- `DllMain` runs the callback while holding the loader lock, and `thread_notifications_lackey_dll_deinit_callback` does not need the loader lock, so it does not block a callback call in progress.

- If `thread_notifications_lackey_dll_deinit_callback` is called while holding the loader lock (for example from the `DllMain` of another DLL), no other thread can be in `DllMain`, because the system serializes `DllMain` calls process-wide, so the count is 0 and it does not wait.

- The callback does not wait for the thread that calls `thread_notifications_lackey_dll_deinit_callback`. Users of this module must therefore not call `thread_notifications_lackey_dll_deinit_callback` from the callback, and must not call it while holding a lock that the callback acquires.

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_004: [** `thread_notifications_lackey_dll_deinit_callback` shall set the callback maintained by the module to `NULL`. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_005: [** After setting the callback maintained by the module to `NULL`, `thread_notifications_lackey_dll_deinit_callback` shall call `interlocked_add` with 0 to read the count of thread notification calls in progress. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_006: [** While the count of thread notification calls in progress is not 0: **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_007: [** `thread_notifications_lackey_dll_deinit_callback` shall call `SwitchToThread` to yield the processor. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_008: [** `thread_notifications_lackey_dll_deinit_callback` shall call `interlocked_add` with 0 to read the count of thread notification calls in progress again. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_009: [** If the count of thread notification calls in progress is 0, `thread_notifications_lackey_dll_deinit_callback` shall return. **]**

### DllMain

```c
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved);
```

`DllMain` implements the DLL main entry point.

`DllMain` runs under the loader lock and, at process exit, other DLLs may have already been detached. For this reason it does not initialize or clean up anything (including logging) for process attach/detach.

For thread attach/detach, `DllMain` counts the thread notification calls in progress, so that `thread_notifications_lackey_dll_deinit_callback` can wait for them (see `thread_notifications_lackey_dll_deinit_callback`).

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_005: [** If `fdwReason` is `DLL_PROCESS_ATTACH`: **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_007: [** `DllMain` shall return `TRUE`. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_009: [** If `fdwReason` is `DLL_PROCESS_DETACH`: **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_010: [** `DllMain` shall return `TRUE`. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_011: [** If `fdwReason` is `DLL_THREAD_ATTACH`: **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_001: [** Before reading the callback maintained by the module, `DllMain` shall call `interlocked_increment` to increment the count of thread notification calls in progress. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_013: [** If a callback was passed by the user through a `thread_notifications_lackey_dll_init_callback` call, the callback shall be called with `THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_ATTACH`. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_002: [** After the callback returns, or if no callback was set, `DllMain` shall call `interlocked_decrement` to decrement the count of thread notification calls in progress. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_012: [** `DllMain` shall return `TRUE`. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_014: [** If `fdwReason` is `DLL_THREAD_DETACH`: **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_003: [** Before reading the callback maintained by the module, `DllMain` shall call `interlocked_increment` to increment the count of thread notification calls in progress. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_016: [** If a callback was passed by the user through a `thread_notifications_lackey_dll_init_callback` call, the callback shall be called with `THREAD_NOTIFICATIONS_LACKEY_DLL_REASON_THREAD_DETACH`. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_45_004: [** After the callback returns, or if no callback was set, `DllMain` shall call `interlocked_decrement` to decrement the count of thread notification calls in progress. **]**

- **SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_015: [** `DllMain` shall return `TRUE`. **]**

**SRS_THREAD_NOTIFICATIONS_LACKEY_DLL_01_017: [** If `fdwReason` is any other value, `DllMain` shall terminate the process. **]**
