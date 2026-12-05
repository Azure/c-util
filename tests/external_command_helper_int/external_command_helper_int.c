// Copyright(C) Microsoft Corporation.All rights reserved.
// Licensed under the MIT license. See LICENSE file in the project root for full license information.


#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef WIN32
#include "windows.h"
#else
#include <unistd.h>
#endif


#include "testrunnerswitcher.h"

#include "macro_utils/macro_utils.h"

#include "c_pal/gballoc_hl.h"
#include "c_logging/logger.h"
#include "c_util/rc_string_array.h"

#include "c_util/external_command_helper.h"

TEST_DEFINE_ENUM_TYPE(EXTERNAL_COMMAND_RESULT, EXTERNAL_COMMAND_RESULT_VALUES);

#ifndef EXTERNAL_COMMAND_RELATIVE_PATH
#error EXTERNAL_COMMAND_RELATIVE_PATH must be set!
#endif

// The sample is deployed next to the test binary, which may have been moved after the build (e.g. to another
// agent), so its path is resolved at runtime from the folder of the test binary.
static char external_command_path[4096];
static char command_line[4096 + 128];

static void resolve_external_command_path(void)
{
#ifdef WIN32
    HMODULE test_module;
    ASSERT_IS_TRUE(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)resolve_external_command_path, &test_module));
    DWORD length = GetModuleFileNameA(test_module, external_command_path, sizeof(external_command_path));
    ASSERT_IS_TRUE((length > 0) && (length < sizeof(external_command_path)));
    char* last_separator = strrchr(external_command_path, '\\');
#else
    ssize_t length = readlink("/proc/self/exe", external_command_path, sizeof(external_command_path) - 1);
    ASSERT_IS_TRUE((length > 0) && ((size_t)length < sizeof(external_command_path) - 1));
    external_command_path[length] = '\0';
    char* last_separator = strrchr(external_command_path, '/');
#endif
    ASSERT_IS_NOT_NULL(last_separator);
    last_separator[1] = '\0';
    ASSERT_IS_TRUE(strlen(external_command_path) + sizeof(EXTERNAL_COMMAND_RELATIVE_PATH) <= sizeof(external_command_path));
    (void)strcat(external_command_path, EXTERNAL_COMMAND_RELATIVE_PATH);
}

static const char* make_command_line(const char* arguments)
{
    int written = snprintf(command_line, sizeof(command_line), "%s%s", external_command_path, arguments);
    ASSERT_IS_TRUE((written > 0) && ((size_t)written < sizeof(command_line)));
    return command_line;
}
// If we are building with VLD, then the external_command_sample.exe also has VLD linked.
// The sample exe inherits the test runner's CWD where default_vld.ini is deployed (VLD=on
// with IgnoreFunctionsList). VLD outputs these 5 lines to stdout:
//   Visual Leak Detector read settings from: ...vld.ini
//   Visual Leak Detector Version X.Y.Z installed.
//       Ignorning these functions from leak detection: CryptFindOIDInfo
//       Ignoring these modules from leak detection : dbghelp.dll
//   No memory leaks detected.
//   Visual Leak Detector is now exiting.
// Just ignore those lines
#if defined _DEBUG && defined USE_VLD
#define ADDITIONAL_LINE_COUNT 6
#else
#define ADDITIONAL_LINE_COUNT 0
#endif

BEGIN_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)

TEST_SUITE_INITIALIZE(suite_init)
{
    ASSERT_ARE_EQUAL(int, 0, gballoc_hl_init(NULL, NULL));
    resolve_external_command_path();
}

TEST_SUITE_CLEANUP(suite_cleanup)
{
    gballoc_hl_deinit();
}

TEST_FUNCTION_INITIALIZE(function_initialize)
{
}

TEST_FUNCTION(external_command_helper_runs_with_no_output_returns_0)
{
    // arrange
    RC_STRING_ARRAY* lines;
    int exit_code;

    // act
    EXTERNAL_COMMAND_RESULT result = external_command_helper_execute(make_command_line(""), &lines, &exit_code);

    // assert
    ASSERT_ARE_EQUAL(EXTERNAL_COMMAND_RESULT, EXTERNAL_COMMAND_OK, result);
    ASSERT_ARE_EQUAL(int, 0, exit_code);
    ASSERT_IS_NOT_NULL(lines);
    ASSERT_ARE_EQUAL(uint32_t, 0 + ADDITIONAL_LINE_COUNT, lines->count);

    // cleanup
    rc_string_array_destroy(lines);
}

TEST_FUNCTION(external_command_helper_runs_with_no_output_returns_42)
{
    // arrange
    RC_STRING_ARRAY* lines;
    int exit_code;

    // act
    EXTERNAL_COMMAND_RESULT result = external_command_helper_execute(make_command_line(" 42"), &lines, &exit_code);

    // assert
    ASSERT_ARE_EQUAL(EXTERNAL_COMMAND_RESULT, EXTERNAL_COMMAND_OK, result);
    ASSERT_ARE_EQUAL(int, 42, exit_code);
    ASSERT_IS_NOT_NULL(lines);
    ASSERT_ARE_EQUAL(uint32_t, 0 + ADDITIONAL_LINE_COUNT, lines->count);

    // cleanup
    rc_string_array_destroy(lines);
}

TEST_FUNCTION(external_command_helper_runs_with_1_line_output_returns_0)
{
    // arrange
    RC_STRING_ARRAY* lines;
    int exit_code;

    // act
    EXTERNAL_COMMAND_RESULT result = external_command_helper_execute(make_command_line(" hello_world_line_1"), &lines, &exit_code);

    // assert
    ASSERT_ARE_EQUAL(EXTERNAL_COMMAND_RESULT, EXTERNAL_COMMAND_OK, result);
    ASSERT_ARE_EQUAL(int, 0, exit_code);
    ASSERT_IS_NOT_NULL(lines);
    ASSERT_ARE_EQUAL(uint32_t, 1 + ADDITIONAL_LINE_COUNT, lines->count);
    ASSERT_ARE_EQUAL(char_ptr, "hello_world_line_1", lines->string_array[0]->string);

    // cleanup
    rc_string_array_destroy(lines);
}

TEST_FUNCTION(external_command_helper_runs_with_3_lines_output_returns_0)
{
    // arrange
    RC_STRING_ARRAY* lines;
    int exit_code;

    // act
    EXTERNAL_COMMAND_RESULT result = external_command_helper_execute(make_command_line(" hello_world_line_1 the_next_line zzz"), &lines, &exit_code);

    // assert
    ASSERT_ARE_EQUAL(EXTERNAL_COMMAND_RESULT, EXTERNAL_COMMAND_OK, result);
    ASSERT_ARE_EQUAL(int, 0, exit_code);
    ASSERT_IS_NOT_NULL(lines);
    ASSERT_ARE_EQUAL(uint32_t, 3 + ADDITIONAL_LINE_COUNT, lines->count);
    ASSERT_ARE_EQUAL(char_ptr, "hello_world_line_1", lines->string_array[0]->string);
    ASSERT_ARE_EQUAL(char_ptr, "the_next_line", lines->string_array[1]->string);
    ASSERT_ARE_EQUAL(char_ptr, "zzz", lines->string_array[2]->string);

    // cleanup
    rc_string_array_destroy(lines);
}

TEST_FUNCTION(external_command_helper_runs_with_3_lines_output_returns_1)
{
    // arrange
    RC_STRING_ARRAY* lines;
    int exit_code;

    // act
    EXTERNAL_COMMAND_RESULT result = external_command_helper_execute(make_command_line(" hello_world_line_1 the_next_line zzz 1"), &lines, &exit_code);

    // assert
    ASSERT_ARE_EQUAL(EXTERNAL_COMMAND_RESULT, EXTERNAL_COMMAND_OK, result);
    ASSERT_ARE_EQUAL(int, 1, exit_code);
    ASSERT_IS_NOT_NULL(lines);
    ASSERT_ARE_EQUAL(uint32_t, 3 + ADDITIONAL_LINE_COUNT, lines->count);
    ASSERT_ARE_EQUAL(char_ptr, "hello_world_line_1", lines->string_array[0]->string);
    ASSERT_ARE_EQUAL(char_ptr, "the_next_line", lines->string_array[1]->string);
    ASSERT_ARE_EQUAL(char_ptr, "zzz", lines->string_array[2]->string);

    // cleanup
    rc_string_array_destroy(lines);
}

END_TEST_SUITE(TEST_SUITE_NAME_FROM_CMAKE)
