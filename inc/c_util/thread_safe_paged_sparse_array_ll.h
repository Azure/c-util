// Copyright (c) Microsoft. All rights reserved.
// Licensed under the MIT license. See LICENSE file in the project root for full license information.

#ifndef THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_H
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_H

#ifdef __cplusplus
#include <cinttypes>
#include <cstddef>
#include <cstring>
#else // __cplusplus
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#endif // __cplusplus

#include "macro_utils/macro_utils.h"

#include "c_logging/logger.h"

#include "c_pal/gballoc_hl.h"
#include "c_pal/gballoc_hl_redirect.h"
#include "c_pal/interlocked.h"
#include "c_pal/srw_lock_ll.h"
#include "c_pal/sync.h"
#include "c_pal/thandle_ll.h"

#include "umock_c/umock_c_prod.h"

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT_VALUES \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_OK, \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS, \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ALREADY_ALLOCATED, \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ERROR

MU_DEFINE_ENUM(THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT_VALUES)

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT_VALUES \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_OK, \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS, \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_NOT_ALLOCATED

MU_DEFINE_ENUM(THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT, THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT_VALUES)

/*the index after the last index of the page that starts at first_index, the last page of the array can have fewer than page_size indexes*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE_END_INDEX(first_index, page_size, max_size) \
    ((((max_size) - (first_index)) < (page_size)) ? (max_size) : ((first_index) + (page_size)))

/*string literal that describes a thread safe paged sparse array type, used in logs*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) "THREAD_SAFE_PAGED_SPARSE_ARRAY(" MU_TOSTRING(T) ")"

/*the state of an index, which is the lock of its element, is FREE, ALLOCATING, ALLOCATED or RELEASING plus the number of ACQUIRE_ITEM calls that are copying the item out (the copy call count)*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE 0
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING 0x10000000
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED 0x40000000
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING 0x20000000
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_COPY_CALL_COUNT_MASK 0x0FFFFFFF

/*the page record of a page*/
typedef struct THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE_TAG
{
    SRW_LOCK_LL lock;
    volatile_atomic int32_t allocated_count;
    void* volatile_atomic items;
} THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE;

/*THREAD_SAFE_PAGED_SPARSE_ARRAY is backed by a THANDLE build on the structure below*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_STRUCT_TYPE_NAME_TAG(T) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T), _TAG)

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_STRUCT_, T)

/*custom item copy function type, dst is not initialized when it is called (for a THANDLE, the function calls THANDLE_INITIALIZE)*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC_, T)
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_ITEM_COPY_FUNC_TYPE(T) typedef void (*THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T))(T* dst, T* src)

/*custom item dispose function type (for a THANDLE, the function calls THANDLE_ASSIGN with NULL)*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC_, T)
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_ITEM_DISPOSE_FUNC_TYPE(T) typedef void (*THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T))(T* item)

/*THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T) introduces the base type that holds the thread safe paged sparse array*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_STRUCT_TYPE(T)                  \
THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_ITEM_COPY_FUNC_TYPE(T);                 \
THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_ITEM_DISPOSE_FUNC_TYPE(T);              \
typedef struct THREAD_SAFE_PAGED_SPARSE_ARRAY_STRUCT_TYPE_NAME_TAG(T)         \
{                                                                             \
    uint64_t max_size;                                                        \
    uint64_t page_size;                                                       \
    uint64_t page_count;                                                      \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T) item_copy_func;       \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T) item_dispose_func; \
    volatile_atomic int32_t* states;                                          \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE pages[];                              \
} THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T);                             \


/*THREAD_SAFE_PAGED_SPARSE_ARRAY is-a THANDLE*/
/*given a type "T" THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T) expands to the name of the type. */
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T) THANDLE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T))

/*because THREAD_SAFE_PAGED_SPARSE_ARRAY is a THANDLE, all THANDLE's macro APIs are useable with THREAD_SAFE_PAGED_SPARSE_ARRAY.*/
/*the below are just shortcuts of THANDLE's public ones*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_INITIALIZE(T) THANDLE_INITIALIZE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T))
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ASSIGN(T) THANDLE_ASSIGN(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T))
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_MOVE(T) THANDLE_MOVE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T))
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_INITIALIZE_MOVE(T) THANDLE_INITIALIZE_MOVE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T))

/*introduces a new name for a function that returns a THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T)*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE_NAME(C) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE_, C)
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE(C) THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE_NAME(C)

/*introduces a name for the dispose function that is called when THREAD_SAFE_PAGED_SPARSE_ARRAY ref count goes to 0*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_DISPOSE_NAME(C) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_DISPOSE_, C)

/*introduces a name for the allocate function*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE_NAME(C) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE_, C)
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE(C) THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE_NAME(C)

/*introduces a name for the release function*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE_NAME(C) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE_, C)
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE(C) THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE_NAME(C)

/*introduces a name for the acquire item function*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM_NAME(C) MU_C2(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM_, C)
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM(C) THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM_NAME(C)

/*introduces a function declaration for thread_safe_paged_sparse_array_create*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE_DECLARE(C, T) \
    MOCKABLE_FUNCTION(, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T), THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE(C), uint64_t, max_size, uint64_t, page_size, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T), item_copy_func, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T), item_dispose_func);

/*introduces a function declaration for thread_safe_paged_sparse_array_allocate*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE_DECLARE(C, T) \
    MOCKABLE_FUNCTION(, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE(C), THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T), paged_sparse_array, uint64_t, index, T*, item);

/*introduces a function declaration for thread_safe_paged_sparse_array_release*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE_DECLARE(C, T) \
    MOCKABLE_FUNCTION(, void, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE(C), THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T), paged_sparse_array, uint64_t, index);

/*introduces a function declaration for thread_safe_paged_sparse_array_acquire_item*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM_DECLARE(C, T) \
    MOCKABLE_FUNCTION(, THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM(C), THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T), paged_sparse_array, uint64_t, index, T*, item);

/*introduces a function definition for freeing the allocated resources for a THREAD_SAFE_PAGED_SPARSE_ARRAY*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_DISPOSE_DEFINE(C, T)                                                                                                             \
static void THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_DISPOSE_NAME(C)(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)* paged_sparse_array)                                          \
{                                                                                                                                                                          \
    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_248: [ For each page record: ]*/                                                                                        \
    for (uint64_t page_index = 0; page_index < paged_sparse_array->page_count; page_index++)                                                                               \
    {                                                                                                                                                                      \
        T* items = (T*)paged_sparse_array->pages[page_index].items;                                                                                                        \
        if (items == NULL)                                                                                                                                                 \
        {                                                                                                                                                                  \
            /* do nothing, the page is not allocated */                                                                                                                    \
        }                                                                                                                                                                  \
        else                                                                                                                                                               \
        {                                                                                                                                                                  \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_155: [ If the items of the page record are not NULL: ]*/                                                        \
            if (paged_sparse_array->item_dispose_func == NULL)                                                                                                             \
            {                                                                                                                                                              \
                /* do nothing, there is no item dispose function */                                                                                                        \
            }                                                                                                                                                              \
            else                                                                                                                                                           \
            {                                                                                                                                                              \
                uint64_t first_index = page_index * paged_sparse_array->page_size;                                                                                         \
                uint64_t end_index = THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE_END_INDEX(first_index, paged_sparse_array->page_size, paged_sparse_array->max_size);              \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_249: [ For each index of the page: ]*/                                                                      \
                for (uint64_t index = first_index; index < end_index; index++)                                                                                             \
                {                                                                                                                                                          \
                    if ((paged_sparse_array->states[index] & THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED) == 0)                                                         \
                    {                                                                                                                                                      \
                        /* do nothing, the element is not allocated */                                                                                                     \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_012: [ If the item_dispose_func passed to THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) is not NULL and the state of the index is THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED, THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T) shall call item_dispose_func with a pointer to the item of the index. ]*/ \
                        paged_sparse_array->item_dispose_func(&items[index - first_index]);                                                                                \
                    }                                                                                                                                                      \
                }                                                                                                                                                          \
            }                                                                                                                                                              \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_156: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T) shall call free with the items of the page record. ]*/         \
            free((void*)items);                                                                                                                                            \
        }                                                                                                                                                                  \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_225: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T) shall call srw_lock_ll_deinit with the lock of the page record. ]*/ \
        srw_lock_ll_deinit(&paged_sparse_array->pages[page_index].lock);                                                                                                   \
    }                                                                                                                                                                      \
    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_217: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T) shall call free with the states. ]*/                                   \
    free((void*)paged_sparse_array->states);                                                                                                                               \
}

/*introduces a function definition for thread_safe_paged_sparse_array_create*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE_DEFINE(C, T)                                                                                                              \
THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T) THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_CREATE(C)(uint64_t max_size, uint64_t page_size, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T) item_copy_func, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T) item_dispose_func) \
{                                                                                                                                                                          \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)* result;                                                                                                                \
    if (                                                                                                                                                                   \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_109: [ If only one of item_copy_func and item_dispose_func is NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/ \
        ((item_copy_func == NULL) != (item_dispose_func == NULL)) ||                                                                                                       \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_150: [ If max_size is 0, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/                   \
        (max_size == 0) ||                                                                                                                                                 \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_151: [ If page_size is 0, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/                  \
        (page_size == 0) ||                                                                                                                                                \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_223: [ If page_size is greater than INT32_MAX, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/ \
        (page_size > (uint64_t)INT32_MAX)                                                                                                                                  \
        )                                                                                                                                                                  \
    {                                                                                                                                                                      \
        LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " uint64_t max_size=%" PRIu64 ", uint64_t page_size=%" PRIu64 ", item_copy_func=%p, item_dispose_func=%p", \
            max_size, page_size, item_copy_func, item_dispose_func);                                                                                                       \
        result = NULL;                                                                                                                                                     \
    }                                                                                                                                                                      \
    else                                                                                                                                                                   \
    {                                                                                                                                                                      \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_216: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall call calloc to allocate a state for each of the max_size indexes. ]*/ \
        volatile_atomic int32_t* states = calloc((size_t)max_size, sizeof(int32_t));                                                                                       \
        if (states == NULL)                                                                                                                                                \
        {                                                                                                                                                                  \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_010: [ If there are any other errors, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/  \
            LogError("failure in calloc(max_size=%" PRIu64 ", sizeof(int32_t)=%zu) for " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) ", uint64_t page_size=%" PRIu64 ", item_copy_func=%p, item_dispose_func=%p", \
                max_size, sizeof(int32_t), page_size, item_copy_func, item_dispose_func);                                                                                  \
            result = NULL;                                                                                                                                                 \
        }                                                                                                                                                                  \
        else                                                                                                                                                               \
        {                                                                                                                                                                  \
            uint64_t page_count = (max_size / page_size) + (((max_size % page_size) == 0) ? 0 : 1);                                                                        \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_152: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall call THANDLE_MALLOC_FLEX with THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T) as the dispose function to allocate the array with max_size divided by page_size page records, rounded up. ]*/ \
            result = THANDLE_MALLOC_FLEX(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(C))(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_DISPOSE_NAME(C), page_count, sizeof(THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE)); \
            if (result == NULL)                                                                                                                                            \
            {                                                                                                                                                              \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_010: [ If there are any other errors, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/ \
                LogError("failure in THANDLE_MALLOC_FLEX(" THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) ")(page_count=%" PRIu64 ", sizeof(THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE)=%zu), uint64_t max_size=%" PRIu64 ", uint64_t page_size=%" PRIu64 ", item_copy_func=%p, item_dispose_func=%p", \
                    page_count, sizeof(THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE), max_size, page_size, item_copy_func, item_dispose_func);                                      \
                free((void*)states);                                                                                                                                       \
            }                                                                                                                                                              \
            else                                                                                                                                                           \
            {                                                                                                                                                              \
                uint64_t page_index;                                                                                                                                       \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_247: [ For each page record: ]*/                                                                            \
                for (page_index = 0; page_index < page_count; page_index++)                                                                                                \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_153: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall set the items of the page record to NULL and its allocated_count to 0. ]*/ \
                    result->pages[page_index].items = NULL;                                                                                                                \
                    result->pages[page_index].allocated_count = 0;                                                                                                         \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_224: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall call srw_lock_ll_init with the lock of the page record. ]*/ \
                    int lock_init_result = srw_lock_ll_init(&result->pages[page_index].lock);                                                                              \
                    if (lock_init_result != 0)                                                                                                                             \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_010: [ If there are any other errors, THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall fail and return NULL. ]*/ \
                        LogError("failure in srw_lock_ll_init(&pages[%" PRIu64 "].lock)=%d for " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) ", uint64_t max_size=%" PRIu64 ", uint64_t page_size=%" PRIu64 ", page_count=%" PRIu64 ", item_copy_func=%p, item_dispose_func=%p", \
                            page_index, lock_init_result, max_size, page_size, page_count, item_copy_func, item_dispose_func);                                             \
                        break;                                                                                                                                             \
                    }                                                                                                                                                      \
                }                                                                                                                                                          \
                if (page_index < page_count)                                                                                                                               \
                {                                                                                                                                                          \
                    for (uint64_t initialized_page_index = 0; initialized_page_index < page_index; initialized_page_index++)                                               \
                    {                                                                                                                                                      \
                        srw_lock_ll_deinit(&result->pages[initialized_page_index].lock);                                                                                   \
                    }                                                                                                                                                      \
                    THANDLE_FREE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(C))(result);                                                                                  \
                    result = NULL;                                                                                                                                         \
                    free((void*)states);                                                                                                                                   \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    result->max_size = max_size;                                                                                                                           \
                    result->page_size = page_size;                                                                                                                         \
                    result->page_count = page_count;                                                                                                                       \
                    result->item_copy_func = item_copy_func;                                                                                                               \
                    result->item_dispose_func = item_dispose_func;                                                                                                         \
                    result->states = states;                                                                                                                               \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_009: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) shall succeed and return a non-NULL value. ]*/          \
                }                                                                                                                                                          \
            }                                                                                                                                                              \
        }                                                                                                                                                                  \
    }                                                                                                                                                                      \
    return result;                                                                                                                                                         \
}

/*introduces a function definition for thread_safe_paged_sparse_array_allocate*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE_DEFINE(C, T)                                                                                                            \
THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ALLOCATE(C)(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T) paged_sparse_array, uint64_t index, T* item) \
{                                                                                                                                                                          \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT result;                                                                                                                 \
    if (                                                                                                                                                                   \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_157: [ If paged_sparse_array is NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS. ]*/ \
        (paged_sparse_array == NULL) ||                                                                                                                                    \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_158: [ If item is NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS. ]*/ \
        (item == NULL)                                                                                                                                                     \
        )                                                                                                                                                                  \
    {                                                                                                                                                                      \
        result = THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS;                                                                                                     \
        LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", " MU_TOSTRING(T) "* item=%p, result=%" PRI_MU_ENUM "", \
            paged_sparse_array, index, item, MU_ENUM_VALUE(THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT, result));                                                       \
    }                                                                                                                                                                      \
    else                                                                                                                                                                   \
    {                                                                                                                                                                      \
        THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)* array = THANDLE_GET_T(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(C))(paged_sparse_array);                         \
        if (index >= array->max_size)                                                                                                                                      \
        {                                                                                                                                                                  \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_159: [ If index is greater than or equal to max_size, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS. ]*/ \
            result = THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS;                                                                                                 \
            LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 " out of bound, max_size=%" PRIu64 ", page_size=%" PRIu64 ", " MU_TOSTRING(T) "* item=%p, result=%" PRI_MU_ENUM "", \
                paged_sparse_array, index, array->max_size, array->page_size, item, MU_ENUM_VALUE(THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT, result));                \
        }                                                                                                                                                                  \
        else                                                                                                                                                               \
        {                                                                                                                                                                  \
            uint64_t page_index = index / array->page_size;                                                                                                                \
            volatile_atomic int32_t* element_state = &array->states[index];                                                                                                \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_166: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call interlocked_compare_exchange to change the state of index from THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE to THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING. ]*/ \
            int32_t state = interlocked_compare_exchange(element_state, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE);       \
            if (state != THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE)                                                                                                        \
            {                                                                                                                                                              \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_218: [ If the state of index was not THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ALREADY_ALLOCATED. ]*/ \
                result = THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ALREADY_ALLOCATED;                                                                                        \
                LogError("element is not free, state=0x%" PRIx32 ", in " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", page_index=%" PRIu64 ", max_size=%" PRIu64 ", page_size=%" PRIu64 ", " MU_TOSTRING(T) "* item=%p, result=%" PRI_MU_ENUM "", \
                    (uint32_t)state, paged_sparse_array, index, page_index, array->max_size, array->page_size, item, MU_ENUM_VALUE(THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT, result)); \
            }                                                                                                                                                              \
            else                                                                                                                                                           \
            {                                                                                                                                                              \
                THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE* page = &array->pages[page_index];                                                                                     \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_226: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call srw_lock_ll_acquire_shared with the lock of the page of index. ]*/ \
                srw_lock_ll_acquire_shared(&page->lock);                                                                                                                   \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_227: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call interlocked_compare_exchange_pointer with the items of the page, NULL as the exchange value and NULL as the comparand, to read the items. ]*/ \
                T* items = (T*)interlocked_compare_exchange_pointer(&page->items, NULL, NULL);                                                                             \
                if (items != NULL)                                                                                                                                         \
                {                                                                                                                                                          \
                    /* do nothing, the page is allocated */                                                                                                                \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_161: [ If the items are NULL: ]*/                                                                       \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_219: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call malloc_2 to allocate page_size items. ]*/  \
                    T* allocated_items = (T*)malloc_2((size_t)array->page_size, sizeof(T));                                                                                \
                    if (allocated_items == NULL)                                                                                                                           \
                    {                                                                                                                                                      \
                        LogError("failure in malloc_2(page_size=%" PRIu64 ", sizeof(" MU_TOSTRING(T) ")=%zu) for " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", page_index=%" PRIu64 ", max_size=%" PRIu64 "", \
                            array->page_size, sizeof(T), paged_sparse_array, index, page_index, array->max_size);                                                          \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_164: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call interlocked_compare_exchange_pointer to set the items of the page to the allocated items if they are NULL. ]*/ \
                        items = (T*)interlocked_compare_exchange_pointer(&page->items, (void*)allocated_items, NULL);                                                      \
                        if (items == NULL)                                                                                                                                 \
                        {                                                                                                                                                  \
                            items = allocated_items;                                                                                                                       \
                        }                                                                                                                                                  \
                        else                                                                                                                                               \
                        {                                                                                                                                                  \
                            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_165: [ If the items of the page were not NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call free with the allocated items. ]*/ \
                            free((void*)allocated_items);                                                                                                                  \
                        }                                                                                                                                                  \
                    }                                                                                                                                                      \
                }                                                                                                                                                          \
                if (items == NULL)                                                                                                                                         \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_228: [ If malloc_2 fails: ]*/                                                                           \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_238: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call srw_lock_ll_release_shared with the lock of the page. ]*/ \
                    srw_lock_ll_release_shared(&page->lock);                                                                                                               \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_239: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call interlocked_exchange to set the state of index to THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE. ]*/ \
                    (void)interlocked_exchange(element_state, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE);                                                                  \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_240: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ERROR. ]*/ \
                    result = THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ERROR;                                                                                                \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_229: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call interlocked_increment to add 1 to the allocated_count of the page. ]*/ \
                    (void)interlocked_increment(&page->allocated_count);                                                                                                   \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_230: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call srw_lock_ll_release_shared with the lock of the page. ]*/ \
                    srw_lock_ll_release_shared(&page->lock);                                                                                                               \
                    T* page_item = &items[index % array->page_size];                                                                                                       \
                    if (array->item_copy_func != NULL)                                                                                                                     \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_113: [ If the item_copy_func passed to THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) is not NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call item_copy_func with a pointer to the item of index as dst and item as src. ]*/ \
                        array->item_copy_func(page_item, item);                                                                                                            \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_114: [ Otherwise, THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall copy item to the item of index. ]*/ \
                        (void)memcpy((void*)page_item, (void*)item, sizeof(T));                                                                                            \
                    }                                                                                                                                                      \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_168: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall call interlocked_exchange to set the state of index to THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED. ]*/ \
                    (void)interlocked_exchange(element_state, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED);                                                             \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_169: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T) shall succeed and return THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_OK. ]*/ \
                    result = THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_OK;                                                                                                   \
                }                                                                                                                                                          \
            }                                                                                                                                                              \
        }                                                                                                                                                                  \
    }                                                                                                                                                                      \
    return result;                                                                                                                                                         \
}

/*introduces a function definition for thread_safe_paged_sparse_array_release*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE_DEFINE(C, T)                                                                                                             \
void THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_RELEASE(C)(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T) paged_sparse_array, uint64_t index)                                                 \
{                                                                                                                                                                          \
    if (paged_sparse_array == NULL)                                                                                                                                        \
    {                                                                                                                                                                      \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_054: [ If paged_sparse_array is NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall return. ]*/                   \
        LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 "",                              \
            paged_sparse_array, index);                                                                                                                                    \
    }                                                                                                                                                                      \
    else                                                                                                                                                                   \
    {                                                                                                                                                                      \
        THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)* array = THANDLE_GET_T(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(C))(paged_sparse_array);                         \
        if (index >= array->max_size)                                                                                                                                      \
        {                                                                                                                                                                  \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_055: [ If index is greater than or equal to max_size, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall return. ]*/ \
            LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 " out of bound, max_size=%" PRIu64 ", page_size=%" PRIu64 "", \
                paged_sparse_array, index, array->max_size, array->page_size);                                                                                             \
        }                                                                                                                                                                  \
        else                                                                                                                                                               \
        {                                                                                                                                                                  \
            uint64_t page_index = index / array->page_size;                                                                                                                \
            THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE* page = &array->pages[page_index];                                                                                         \
            volatile_atomic int32_t* element_state = &array->states[index];                                                                                                \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_206: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_compare_exchange_pointer with the items of the page of index, NULL as the exchange value and NULL as the comparand, to read the items. ]*/ \
            T* items = (T*)interlocked_compare_exchange_pointer(&page->items, NULL, NULL);                                                                                 \
            if (items == NULL)                                                                                                                                             \
            {                                                                                                                                                              \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_207: [ If the items are NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall return. ]*/                   \
                LogError("the page of the element is not allocated in " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", page_index=%" PRIu64 ", max_size=%" PRIu64 ", page_size=%" PRIu64 "", \
                    paged_sparse_array, index, page_index, array->max_size, array->page_size);                                                                             \
            }                                                                                                                                                              \
            else                                                                                                                                                           \
            {                                                                                                                                                              \
                bool is_releasing = false;                                                                                                                                 \
                bool is_allocated = true;                                                                                                                                  \
                int32_t state = THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED;                                                                                            \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_241: [ Until THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) changes the state of index from THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED plus a copy call count to THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING plus the same copy call count: ]*/ \
                while (is_allocated && !is_releasing)                                                                                                                      \
                {                                                                                                                                                          \
                    int32_t releasing_state = THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING | (state & THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_COPY_CALL_COUNT_MASK);        \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_242: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_compare_exchange to change the state of index to THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING plus the copy call count of the expected state, passing THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED as the expected state the first time and the state that interlocked_compare_exchange last returned after that. ]*/ \
                    int32_t previous_state = interlocked_compare_exchange(element_state, releasing_state, state);                                                          \
                    if (previous_state == state)                                                                                                                           \
                    {                                                                                                                                                      \
                        is_releasing = true;                                                                                                                               \
                        state = releasing_state;                                                                                                                           \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        if ((previous_state & THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED) == 0)                                                                        \
                        {                                                                                                                                                  \
                            is_allocated = false;                                                                                                                          \
                        }                                                                                                                                                  \
                        else                                                                                                                                               \
                        {                                                                                                                                                  \
                            /* another call changed the copy call count, try again with the new state */                                                                   \
                        }                                                                                                                                                  \
                        state = previous_state;                                                                                                                            \
                    }                                                                                                                                                      \
                }                                                                                                                                                          \
                if (!is_allocated)                                                                                                                                         \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_210: [ If the state that interlocked_compare_exchange returned is THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING or THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING plus a copy call count, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall return. ]*/ \
                    LogError("the element is not allocated, state=0x%" PRIx32 ", in " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", page_index=%" PRIu64 ", max_size=%" PRIu64 ", page_size=%" PRIu64 "", \
                        (uint32_t)state, paged_sparse_array, index, page_index, array->max_size, array->page_size);                                                        \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_243: [ While the state of index is THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING plus a copy call count that is not 0: ]*/ \
                    while (state != THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING)                                                                                        \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_188: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call wait_on_address with the state of index, the state that it last read and UINT32_MAX. ]*/ \
                        WAIT_ON_ADDRESS_RESULT wait_result = wait_on_address(element_state, state, UINT32_MAX);                                                            \
                        if (wait_result != WAIT_ON_ADDRESS_OK)                                                                                                             \
                        {                                                                                                                                                  \
                            LogError("failure in wait_on_address(element_state=%p, state=0x%" PRIx32 ", UINT32_MAX)=%" PRI_MU_ENUM " for " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", page_index=%" PRIu64 "", \
                                (void*)element_state, (uint32_t)state, MU_ENUM_VALUE(WAIT_ON_ADDRESS_RESULT, wait_result), paged_sparse_array, index, page_index);         \
                        }                                                                                                                                                  \
                        else                                                                                                                                               \
                        {                                                                                                                                                  \
                            /* do nothing, a copy call finished */                                                                                                         \
                        }                                                                                                                                                  \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_250: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_add with the state of index and 0 to read the state. ]*/ \
                        state = interlocked_add(element_state, 0);                                                                                                         \
                    }                                                                                                                                                      \
                    T* page_item = &items[index % array->page_size];                                                                                                       \
                    if (array->item_dispose_func != NULL)                                                                                                                  \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_244: [ If the item_dispose_func passed to THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) is not NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call item_dispose_func with a pointer to the item of index. ]*/ \
                        array->item_dispose_func(page_item);                                                                                                               \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        /* do nothing, there is no item dispose function */                                                                                                \
                    }                                                                                                                                                      \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_245: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_exchange to set the state of index to THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE. ]*/ \
                    (void)interlocked_exchange(element_state, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE);                                                                  \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_231: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_decrement to subtract 1 from the allocated_count of the page of index. ]*/ \
                    if (interlocked_decrement(&page->allocated_count) != 0)                                                                                                \
                    {                                                                                                                                                      \
                        /* do nothing, the page has other allocated elements */                                                                                            \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_232: [ If the allocated_count of the page is then 0: ]*/                                            \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_233: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call srw_lock_ll_acquire_exclusive with the lock of the page. ]*/ \
                        srw_lock_ll_acquire_exclusive(&page->lock);                                                                                                        \
                        void* page_items = NULL;                                                                                                                           \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_234: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_add with the allocated_count of the page and 0 to read the allocated_count. ]*/ \
                        if (interlocked_add(&page->allocated_count, 0) != 0)                                                                                               \
                        {                                                                                                                                                  \
                            /* do nothing, an ALLOCATE allocated an element of the page meanwhile */                                                                       \
                        }                                                                                                                                                  \
                        else                                                                                                                                               \
                        {                                                                                                                                                  \
                            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_235: [ If the allocated_count that interlocked_add returned is 0, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call interlocked_exchange_pointer to set the items of the page to NULL. ]*/ \
                            page_items = interlocked_exchange_pointer(&page->items, NULL);                                                                                 \
                        }                                                                                                                                                  \
                        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_236: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call srw_lock_ll_release_exclusive with the lock of the page. ]*/ \
                        srw_lock_ll_release_exclusive(&page->lock);                                                                                                        \
                        if (page_items == NULL)                                                                                                                            \
                        {                                                                                                                                                  \
                            /* do nothing, the page has allocated elements again or another RELEASE freed its items */                                                     \
                        }                                                                                                                                                  \
                        else                                                                                                                                               \
                        {                                                                                                                                                  \
                            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_237: [ If the items that interlocked_exchange_pointer returned are not NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T) shall call free with them. ]*/ \
                            free(page_items);                                                                                                                              \
                        }                                                                                                                                                  \
                    }                                                                                                                                                      \
                }                                                                                                                                                          \
            }                                                                                                                                                              \
        }                                                                                                                                                                  \
    }                                                                                                                                                                      \
}

/*introduces a function definition for thread_safe_paged_sparse_array_acquire_item*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM_DEFINE(C, T)                                                                                                        \
THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ACQUIRE_ITEM(C)(THREAD_SAFE_PAGED_SPARSE_ARRAY_LL(T) paged_sparse_array, uint64_t index, T* item) \
{                                                                                                                                                                          \
    THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT result;                                                                                                                      \
    if (                                                                                                                                                                   \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_170: [ If paged_sparse_array is NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS. ]*/ \
        (paged_sparse_array == NULL) ||                                                                                                                                    \
        /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_171: [ If item is NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS. ]*/ \
        (item == NULL)                                                                                                                                                     \
        )                                                                                                                                                                  \
    {                                                                                                                                                                      \
        result = THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS;                                                                                                          \
        LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 ", " MU_TOSTRING(T) "* item=%p, result=%" PRI_MU_ENUM "", \
            paged_sparse_array, index, item, MU_ENUM_VALUE(THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT, result));                                                            \
    }                                                                                                                                                                      \
    else                                                                                                                                                                   \
    {                                                                                                                                                                      \
        THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)* array = THANDLE_GET_T(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(C))(paged_sparse_array);                         \
        if (index >= array->max_size)                                                                                                                                      \
        {                                                                                                                                                                  \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_172: [ If index is greater than or equal to max_size, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS. ]*/ \
            result = THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS;                                                                                                      \
            LogError("Invalid arguments: " THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_TYPE_STRING(T) " paged_sparse_array=%p, uint64_t index=%" PRIu64 " out of bound, max_size=%" PRIu64 ", page_size=%" PRIu64 ", " MU_TOSTRING(T) "* item=%p, result=%" PRI_MU_ENUM "", \
                paged_sparse_array, index, array->max_size, array->page_size, item, MU_ENUM_VALUE(THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT, result));                     \
        }                                                                                                                                                                  \
        else                                                                                                                                                               \
        {                                                                                                                                                                  \
            volatile_atomic int32_t* element_state = &array->states[index];                                                                                                \
            bool is_counted = false;                                                                                                                                       \
            bool is_allocated = true;                                                                                                                                      \
            int32_t state = THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED;                                                                                                \
            /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_175: [ Until THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) adds 1 to the copy call count in the state of index: ]*/ \
            while (is_allocated && !is_counted)                                                                                                                            \
            {                                                                                                                                                              \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_177: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall call interlocked_compare_exchange to add 1 to the copy call count in the state of index, passing THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED as the expected state the first time and the state that interlocked_compare_exchange last returned after that. ]*/ \
                int32_t previous_state = interlocked_compare_exchange(element_state, state + 1, state);                                                                    \
                if (previous_state == state)                                                                                                                               \
                {                                                                                                                                                          \
                    is_counted = true;                                                                                                                                     \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    if ((previous_state & THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED) == 0)                                                                            \
                    {                                                                                                                                                      \
                        is_allocated = false;                                                                                                                              \
                    }                                                                                                                                                      \
                    else                                                                                                                                                   \
                    {                                                                                                                                                      \
                        /* another call changed the copy call count, try again with the new state */                                                                       \
                    }                                                                                                                                                      \
                    state = previous_state;                                                                                                                                \
                }                                                                                                                                                          \
            }                                                                                                                                                              \
            if (!is_allocated)                                                                                                                                             \
            {                                                                                                                                                              \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_221: [ If the state that interlocked_compare_exchange returned is THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE, THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING or THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING plus a copy call count, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall fail and return THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_NOT_ALLOCATED. ]*/ \
                result = THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_NOT_ALLOCATED;                                                                                                 \
            }                                                                                                                                                              \
            else                                                                                                                                                           \
            {                                                                                                                                                              \
                T* items = (T*)array->pages[index / array->page_size].items;                                                                                               \
                T* page_item = &items[index % array->page_size];                                                                                                           \
                if (array->item_copy_func != NULL)                                                                                                                         \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_126: [ If the item_copy_func passed to THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T) is not NULL, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall call item_copy_func with item as dst and a pointer to the item of index as src. ]*/ \
                    array->item_copy_func(item, page_item);                                                                                                                \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_127: [ Otherwise, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall copy the item of index to item. ]*/ \
                    (void)memcpy((void*)item, (void*)page_item, sizeof(T));                                                                                                \
                }                                                                                                                                                          \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_178: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall call interlocked_decrement to subtract 1 from the copy call count in the state of index. ]*/ \
                state = interlocked_decrement(element_state);                                                                                                              \
                if (state != THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING)                                                                                               \
                {                                                                                                                                                          \
                    /* do nothing, the element is allocated or other copy calls are not finished */                                                                        \
                }                                                                                                                                                          \
                else                                                                                                                                                       \
                {                                                                                                                                                          \
                    /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_246: [ If the state of index is then THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING with no copy calls, THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall call wake_by_address_all with the state of index. ]*/ \
                    wake_by_address_all(element_state);                                                                                                                    \
                }                                                                                                                                                          \
                /* Codes_SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_181: [ THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T) shall succeed and return THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_OK. ]*/ \
                result = THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_OK;                                                                                                            \
            }                                                                                                                                                              \
        }                                                                                                                                                                  \
    }                                                                                                                                                                      \
    return result;                                                                                                                                                         \
}

#endif /*THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_H*/
