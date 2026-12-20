# `watchdog_critical` requirements

## Overview

Use a critical watchdog when the application heap or logging system may be unavailable when arming or firing. Create it while those resources are healthy. Each watchdog reserves one dedicated thread, including when dormant, and initializes a PAL monotonic timer for measuring elapsed time. The worker uses a PAL address wait on the stored deadline rather than scheduling a callback on a thread pool or creating an OS timer.

Arming, disarming, and claiming expiry are ordered by atomic updates to the deadline. If the worker claims a deadline first, the callback is in flight even if it has not entered user code yet. Arm and disarm do not wait for it. A new deadline may be armed while a callback is in flight, but callbacks on the same watchdog execute serially. The no-allocation and no-logging guarantee ends at entry to the caller's callback.

## Exposed API

```c
typedef void(*WATCHDOG_CRITICAL_EXPIRED_CALLBACK)(void* context, const char* message);
typedef struct WATCHDOG_CRITICAL_TAG* WATCHDOG_CRITICAL_HANDLE;

MOCKABLE_FUNCTION(, WATCHDOG_CRITICAL_HANDLE, watchdog_critical_create, THANDLE(RC_STRING), message, WATCHDOG_CRITICAL_EXPIRED_CALLBACK, callback, void*, context);
MOCKABLE_FUNCTION(, int, watchdog_critical_arm, WATCHDOG_CRITICAL_HANDLE, watchdog, uint32_t, timeout_ms);
MOCKABLE_FUNCTION(, int, watchdog_critical_disarm, WATCHDOG_CRITICAL_HANDLE, watchdog);
MOCKABLE_FUNCTION(, void, watchdog_critical_destroy, WATCHDOG_CRITICAL_HANDLE, watchdog);
```

### watchdog_critical_create

Creates a dormant watchdog. The caller owns `context` and must keep it valid until destruction returns. The watchdog retains `message`; a `NULL` message produces an empty string.

**SRS_WATCHDOG_CRITICAL_88_001: [** If `callback` is `NULL`, `watchdog_critical_create` shall fail and return `NULL`. **]**

**SRS_WATCHDOG_CRITICAL_88_002: [** `watchdog_critical_create` shall retain the `message`, store the `callback` and `context`, and return a dormant watchdog with a started worker. **]**

**SRS_WATCHDOG_CRITICAL_88_003: [** On failure, `watchdog_critical_create` shall release any resources it acquired and return `NULL`. **]**

**SRS_WATCHDOG_CRITICAL_88_007: [** The critical watchdog worker shall be dedicated to the watchdog and independent of ordinary watchdog callbacks. **]**

### watchdog_critical_arm

Replaces any unclaimed deadline. A zero timeout makes expiry immediately eligible; a `UINT32_MAX` timeout is finite. If the monotonic clock cannot be read while arming, the arm fails without changing any pending deadline.

**SRS_WATCHDOG_CRITICAL_88_004: [** `watchdog_critical_arm` shall replace any pending deadline with a new one based on `timeout_ms`. **]**

**SRS_WATCHDOG_CRITICAL_88_011: [** If the monotonic clock cannot be read, `watchdog_critical_arm` shall return a nonzero value without changing the pending deadline or logging. **]**

### watchdog_critical_disarm

Cancels an unclaimed deadline without waiting for an in-flight callback.

**SRS_WATCHDOG_CRITICAL_88_005: [** `watchdog_critical_disarm` shall cancel a pending deadline that the worker has not yet claimed. **]**

### Arming, disarming, and expiry

`watchdog_critical_arm` and `watchdog_critical_disarm` return `0` on success. If the worker cannot read the clock for a pending deadline, it treats the deadline as expired rather than risking a missed callback.

**SRS_WATCHDOG_CRITICAL_88_006: [** The worker shall claim an expired deadline at most once and invoke the `callback` with the stored `context` and `message`. **]**

**SRS_WATCHDOG_CRITICAL_88_008: [** Arming, rearming, disarming, and handing off expiry to the callback shall not allocate, free, create a timer, or log. **]**

**SRS_WATCHDOG_CRITICAL_88_010: [** If `watchdog` is `NULL`, `watchdog_critical_arm` and `watchdog_critical_disarm` shall return a nonzero value without logging. **]**

### watchdog_critical_destroy

Destroy from a thread other than the worker, and serialize destroy with external callers using the handle. Destroy prevents the worker from claiming another deadline and waits for a claimed callback to return. If the callback attempts to arm or disarm after destruction has started, that operation returns a nonzero value.

**SRS_WATCHDOG_CRITICAL_88_009: [** `watchdog_critical_destroy` shall cancel pending expiry and wait for the worker to exit before releasing the watchdog. **]**
