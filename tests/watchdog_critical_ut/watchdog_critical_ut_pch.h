// Copyright (c) Microsoft. All rights reserved.

#ifndef WATCHDOG_CRITICAL_UT_PCH_H
#define WATCHDOG_CRITICAL_UT_PCH_H

#include <stdlib.h>
#include <stdint.h>

#include "macro_utils/macro_utils.h"

#include "testrunnerswitcher.h"
#include "umock_c/umock_c.h"
#include "umock_c/umocktypes_charptr.h"
#include "umock_c/umocktypes_stdint.h"

#include "umock_c/umock_c_ENABLE_MOCKS.h"
#include "c_pal/gballoc_hl.h"
#include "c_pal/gballoc_hl_redirect.h"
#include "c_pal/interlocked.h"
#include "c_pal/interlocked_hl.h"
#include "c_pal/sync.h"
#include "c_pal/threadapi.h"
#include "c_pal/timer.h"
#include "c_util/rc_string.h"
#include "umock_c/umock_c_DISABLE_MOCKS.h"

#include "umock_c/umock_c_prod.h"

#include "real_gballoc_hl.h"
#include "real_interlocked.h"
#include "real_rc_string.h"

#include "c_util/watchdog_critical.h"

#endif // WATCHDOG_CRITICAL_UT_PCH_H
