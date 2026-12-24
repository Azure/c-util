# Critical watchdogs for replica fault recovery

Status: proposed (last updated 2026-12-24)

## Summary

A watchdog armed after a fault report cannot recover a process stuck inside that report. Add a critical watchdog to
`c-util` with a worker started before the process needs it. Azure Messaging Store uses it to bound Service Fabric
`ReportFault` calls and to terminate directly when a replica role change stalls.

## Problem

An out-of-memory failure can leave the process heap locked. In the observed failure, `ReportFault` waited for that
heap and the process stayed up until an operator stopped it. Moving the existing watchdog earlier would still leave
allocation, logging, and callback scheduling on the recovery path.

The deadline must not depend on the heap, logging, a new thread, or a callback that makes another Service Fabric
call. A normal fault report must still give Service Fabric a chance to close the replica.

## How it works today

- The [ordinary watchdog](watchdog_requirements.md) creates a timer at start and logs before it calls the expiry
  callback. Other watchdogs on the same pool can occupy its workers.
- Azure Messaging Store arms its 30-second report-fault watchdog after `ReportFault` returns. Two open-failure paths
  call `ReportFault` directly without that watchdog.
- A role-change expiry reports a fault before terminating. The host's CRT abort path can wait for crash-dump
  collection, which can delay Service Fabric recovery even after termination has been requested.

## Design

A critical watchdog owns an independent worker and an absolute monotonic deadline. A replica reserves two watchdogs:
one for fault reports and one for role changes. Both are dormant until needed. The report deadline covers the call
and, for an open replica, the time Service Fabric has to close it.

```mermaid
sequenceDiagram
    participant R as Replica
    participant W as Report watchdog worker
    participant F as Service Fabric
    R->>W: Arm the 30-second deadline
    R->>F: ReportFault
    alt Fault report or recovery stalls
        W->>W: Claim expiry and terminate the host
    else Fault report returns and close completes in time
        F-->>R: Close the replica
        R->>W: Disarm
    end
```

### Critical watchdog contract

`c-util` adds a separate `watchdog_critical` module. It does not change the ordinary watchdog or its threadpool.
The public API is:

```c
typedef struct WATCHDOG_CRITICAL_TAG* WATCHDOG_CRITICAL_HANDLE;
typedef void (*WATCHDOG_CRITICAL_EXPIRED_CALLBACK)(void* context, const char* message);

WATCHDOG_CRITICAL_HANDLE watchdog_critical_create(THANDLE(RC_STRING) message,
    WATCHDOG_CRITICAL_EXPIRED_CALLBACK callback, void* context);
int watchdog_critical_arm(WATCHDOG_CRITICAL_HANDLE watchdog, uint32_t timeout_ms);
int watchdog_critical_disarm(WATCHDOG_CRITICAL_HANDLE watchdog);
void watchdog_critical_destroy(WATCHDOG_CRITICAL_HANDLE watchdog);
```

- **Create:** Retain the optional message and store the callback and context. A null message is passed as an empty
  string. Return a dormant handle only after the worker and clock are ready; otherwise release resources and fail.
- **Arm and disarm:** Arm replaces an unclaimed deadline with one relative to the current monotonic time. A timeout
  of zero is due immediately; every `uint32_t` value is finite. If the clock read fails, leave the deadline unchanged
  and return an error. Disarm cancels an unclaimed deadline without waiting for a callback already claimed.
- **Expire:** The worker claims a due deadline by atomically consuming it. A replacement or cancellation that wins
  before the claim prevents the old expiry. Equal absolute deadlines are interchangeable. If the clock fails while
  a deadline is armed, treat that deadline as due. Callbacks on a handle run serially; an arm can still publish a
  deadline while a prior callback runs. A callback does not occupy any other handle's worker.
- **Destroy:** The caller stops using the handle before destroy and keeps the callback context valid until destroy
  returns. Destroy from outside the worker; cancel pending expiry, join the worker, then release its resources.

Arming, disarming, and the worker up through callback entry use no allocation, deallocation, logging, or wait on an
application lock. `c-pal` provides additive no-log variants of the address wait and monotonic timer read on Windows
and Linux. The worker rechecks the deadline after every wake, timeout, or interruption; a wait error on a valid
address falls back to a short, allocation-free sleep and recheck. A change notification distinguishes a new deadline
from the value the worker is about to wait on, so an arm cannot be lost between the state read and the wait.
Exercise the clock and wait path at startup rather than first use. The no-allocation guarantee for the callback
itself belongs to the caller.

### Replica fault reporting

Azure Messaging Store creates both watchdogs and their fixed diagnostic identities at replica creation, before any
open-time fault can be reported. If either cannot be created, fail replica creation and release partial resources.

For a running replica, keep the state-machine execution reference that excludes close cleanup. The first caller to
claim the fault arms the report watchdog for the existing 30-second interval before fault-state logging, test hooks,
metrics, build-slot release, or the Service Fabric call. Keep the existing fault types and at-most-once reporting.
Duplicate faults neither rearm nor cancel the deadline. A caller refused by the state machine does not report a fault
or arm a timer. Test-enabled builds still record attempted faults on all paths, but on the winning path only after
arm.

For an accepted fault on a live replica, a missing partition, arm failure, `ReportFault` failure, or a caller that
already requests immediate termination takes the direct termination path. A successful non-immediate report leaves
the watchdog armed until close cleanup succeeds. Close must drain the reporting call and finish replica cleanup
before disarming. If expiry already claimed the deadline, close cannot revoke termination. If the ordinary close
watchdog cannot start during this recovery, terminate directly rather than entering the CRT dump path while the
report deadline is armed.

The allowed-drive check failure and disk/open-mode mismatch use the same report watchdog as a call-only guard.
Require exclusive opening admission for both paths so neither can replace a live fault deadline. Arm when
selecting either fault branch and disarm after `ReportFault` returns. Keep the existing transient versus permanent
fault types and unsuccessful open result, including when the call returns a failure. A failed arm or a blocked
call terminates rather than continuing without the guard. No guard is added to other open-time calls.

### Role-change expiry and termination

Keep the transition-specific timeouts and the separate build-slot wait for idle secondaries. Only the role-change
operation that owns the replica's change-role slot may arm the watchdog. Arm before role-change logging or other
transition work and disarm before releasing the slot on success or failure. Refused or overlapping attempts cannot
reset or cancel the owner's deadline. If arming fails, return `E_FAIL` without starting the transition. Replica
destruction drains these operations and joins both watchdog workers before freeing their state.

On role-change expiry, terminate directly. Do not call `ReportFault` from a watchdog worker and do not add a second
30-second window to a role change. This supersedes the alternative of reporting a transient fault first and waiting
for a graceful close after a role-change timeout. Write-timeout and quorum-loss classification remain independent:
this design bounds an existing decision to fault and does not decide which write failures should fault a replica.
Reducing memory growth and failing fast on a stack-overflow exception address earlier steps in the failure and
neither replaces the watchdog.

The Windows host requests termination of itself with `TerminateProcess`, using distinct fixed, nonzero exit codes
for the report-fault and role-change paths. Use `__fastfail` only if the termination call fails. Do not log, collect
a stack, run CRT abort handlers, or request a dump before termination. Service Fabric observes the host exit and
recovers the replica. The deadline bounds when termination is requested on a scheduled worker; pending kernel I/O
can delay when Windows signals that the process has exited.

## Compatibility and rollout

Consume the merged PAL revision in `c-util`, then update Azure Messaging Store's dependency pins to a consistent
PAL and `c-util` revision before adopting the new API. The service keeps the existing timeout settings, wire
protocol, and storage format. No feature flag is needed. Ship in the normal Azure Messaging Store release and use
the normal binary rollback if needed. Ordinary watchdog users, including the replica close watchdog, do not change.

## Testing

- Block an ordinary watchdog callback and exercise a critical watchdog with allocation and logging unavailable.
  Its worker still reaches the callback; a disarm that wins the expiry race suppresses it. A rearm must not deliver
  a stale deadline and destruction must wait for a callback that was already claimed.
- Block a stubbed `ReportFault` in a child host without blocking the watchdog worker. The child exits with the
  report-fault status at the 30-second deadline, within the test's scheduler margin. When the stub instead returns
  and replica close completes before the deadline, the child stays alive past it.
- Let a role change exceed its configured deadline. The host exits with the role-change status without calling
  `ReportFault`. A completed transition cannot expire later, and rejecting a competing transition cannot cancel
  the owner's deadline.

## Alternatives considered

- **Move the ordinary watchdog before `ReportFault`:** Fixes ordering but still allocates and depends on logging
  and a pool callback.
- **Private pool with a minimum thread count:** Does not reserve a worker for each expiry or exclude timer dispatch
  dependencies. A dedicated worker per handle makes the capacity independent of other callbacks.
- **Report a fault on role-change expiry and wait for close:** Gives Service Fabric a graceful path, but requires
  a separate notifier so a blocked report cannot consume the worker. It also extends the established role-change
  deadline. Keep graceful recovery for ordinary fault reports instead.

## Open questions

- **Is two additional idle workers per hosted replica an acceptable resource cost?**
  - Start with two independent workers and verify thread and committed-memory cost at the supported host density
    before release. A shared deadline dispatcher adds a common failure point and is not part of this design.
- **Should emergency termination preserve Watson dumps?**
  - Prefer bounded recovery to synchronous dump collection. Use the exit status and diagnostics already collected
    on the normal fault path; do not make the emergency path depend on diagnostic infrastructure.

## References

- [Windows process termination](https://learn.microsoft.com/windows/win32/api/processthreadsapi/nf-processthreadsapi-terminateprocess)
- [Windows fast fail](https://learn.microsoft.com/cpp/intrinsics/fastfail)
