// Copyright (c) Microsoft. All rights reserved.
// Licensed under the MIT license.See LICENSE file in the project root for full license information.

// Since we mightbe running in an environment where a DllMain exists (like running under VS CppUnittest)
// we want to rename it to something else
#define DllMain DllMain_under_test

// windows.h is included before the rename so that its declaration of SwitchToThread is not renamed
#include "windows.h"

#define SwitchToThread mocked_SwitchToThread

BOOL mocked_SwitchToThread(void);

#include "../../src/thread_notifications_lackey_dll.c"

