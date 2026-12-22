# `thread_safe_paged_sparse_array` requirements

## Overview

`THREAD_SAFE_PAGED_SPARSE_ARRAY` is a sparse array of `max_size` elements that `ALLOCATE`, `RELEASE` and `ACQUIRE_ITEM` can use concurrently. The elements are stored in pages of `page_size` elements: a page is allocated when an element in it is allocated, and freed when its last element is released. `ALLOCATE` copies an item into the array and `ACQUIRE_ITEM` copies it out, so the caller's copy stays valid after the element is released. `item_copy_func` initializes `dst` from `src`, and `dst` is uninitialized when it is called.

`THREAD_SAFE_PAGED_SPARSE_ARRAY(T)` is a `THANDLE` of the structure that holds the array, and all of the `THANDLE`'s API apply to it. The following macros are provided with the same semantics as those of `THANDLE`'s:
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_INITIALIZE(T)`
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_ASSIGN(T)`
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_MOVE(T)`
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_INITIALIZE_MOVE(T)`

## Design

Each index has a `state` in `states`. The `state` is the lock of the element at the index: one of these values plus the number of `ACQUIRE_ITEM` calls that are copying the item out (the copy call count):
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE`: the element is not allocated.
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING`: `ALLOCATE` is copying the item in.
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED`: the element is allocated.
- `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING`: `RELEASE` is waiting for the copy calls to finish and disposing the item.

Each page has a page record (`THREAD_SAFE_PAGED_SPARSE_ARRAY_PAGE`) in `pages`:
- `items`: the items of the page, `NULL` while the page is not allocated. The item of `index` is item `index % page_size` of the page `pages[index / page_size]`.
- `allocated_count`: the number of allocated elements of the page.
- `lock`: an `SRW_LOCK_LL`.

`ALLOCATE` holds the `lock` in shared mode from reading the `items` to adding `1` to the `allocated_count`. The `RELEASE` that brings the `allocated_count` to `0` takes the `lock` in exclusive mode and frees the `items` only if the `allocated_count` is still `0`, since an `ALLOCATE` can add `1` to it first. An allocated element keeps its page allocated, so `ACQUIRE_ITEM` and `RELEASE` use its `items` without the `lock`.

## Threading Model

Concurrent calls behave as follows:
- The items of a new page are uninitialized: `ACQUIRE_ITEM` reads an item only after `ALLOCATE` copied it in.
- `RELEASE` waits for the `ACQUIRE_ITEM` calls that are copying the item, then calls `item_dispose_func` on its own thread. `ALLOCATE` of the `index` fails with `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ALREADY_ALLOCATED` until `RELEASE` has disposed the item.

Callers must follow these rules:
- Only the owner of an `index` releases it, once per allocation: the caller that allocated the `index`, or the caller it was handed over to.
- `item_copy_func` must be safe to call from several threads at once with the same `src`, because `ACQUIRE_ITEM` calls for the same `index` copy its item at the same time.
- `item_copy_func` called by `ACQUIRE_ITEM` must not release the `index` it copies, or wait for a thread that releases it, because `RELEASE` waits for `item_copy_func` to return.

## Exposed API

```c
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

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_ITEM_COPY_FUNC_TYPE(T) typedef void (*THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T))(T* dst, T* src)

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_ITEM_DISPOSE_FUNC_TYPE(T) typedef void (*THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T))(T* item)

/*macros to be used in headers*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_STRUCT_TYPE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DECLARE(T) ...

/*macro to be used in .c files*/
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DEFINE(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE_DECLARE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE_DEFINE(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE_DEFINE(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_DECLARE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_DEFINE(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE_DECLARE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE_DEFINE(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM_DECLARE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM_DEFINE(T) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(C) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(C) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(C) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(C) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(C) ...

#define THREAD_SAFE_PAGED_SPARSE_ARRAY_INITIALIZE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_ASSIGN(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_MOVE(T) ...
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_INITIALIZE_MOVE(T) ...
```

### THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_STRUCT_TYPE(T)

```c
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_STRUCT_TYPE(T) ...
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_STRUCT_TYPE(T)` is a macro to be used in a header declaration. It introduces the item copy and dispose function types (`THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T)` and `THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T)`) and `THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)`.

### THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DECLARE(T)

```c
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DECLARE(T) ...
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DECLARE(T)` is a macro to be used in a header declaration. It declares the APIs as `MOCKABLE_FUNCTION`s.

Example usage:

```c
THREAD_SAFE_PAGED_SPARSE_ARRAY_DEFINE_STRUCT_TYPE(int32_t)
THANDLE_TYPE_DECLARE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(int32_t));
THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DECLARE(int32_t);
```

### THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DEFINE(T)

```c
#define THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DEFINE(T) ...
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DEFINE(T)` is a macro to be used in a .c file to define all the needed functions for `THREAD_SAFE_PAGED_SPARSE_ARRAY(T)`.

Example usage:

```c
THANDLE_TYPE_DEFINE(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(int32_t));
THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPE_DEFINE(int32_t);
```

### THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)

```c
THREAD_SAFE_PAGED_SPARSE_ARRAY(T) THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)(uint64_t max_size, uint64_t page_size, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_COPY_FUNC(T) item_copy_func, THREAD_SAFE_PAGED_SPARSE_ARRAY_LL_ITEM_DISPOSE_FUNC(T) item_dispose_func);
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` creates an array of `max_size` elements in pages of `page_size` elements, with no page allocated. `item_copy_func` copies items into and out of the array and `item_dispose_func` disposes them; without them, items are copied as is.

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_109: [** If only one of `item_copy_func` and `item_dispose_func` is `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall fail and return `NULL`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_150: [** If `max_size` is `0`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall fail and return `NULL`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_151: [** If `page_size` is `0`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall fail and return `NULL`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_223: [** If `page_size` is greater than `INT32_MAX`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall fail and return `NULL`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_216: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall call `calloc` to allocate a `state` for each of the `max_size` indexes. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_152: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall call `THANDLE_MALLOC_FLEX` with `THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)` as the dispose function to allocate the array with `max_size` divided by `page_size` page records, rounded up. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_247: [** For each page record: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_153: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall set the `items` of the page record to `NULL` and its `allocated_count` to `0`. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_224: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall call `srw_lock_ll_init` with the `lock` of the page record. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_009: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall succeed and return a non-`NULL` value. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_010: [** If there are any other errors, `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` shall fail and return `NULL`. **]**

### THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)

```c
static void THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)(THREAD_SAFE_PAGED_SPARSE_ARRAY_TYPEDEF_NAME(T)* paged_sparse_array);
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)` is the dispose function that `THANDLE` calls when the last reference to the array is released.

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_248: [** For each page record: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_155: [** If the `items` of the page record are not `NULL`: **]**

   - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_249: [** For each index of the page: **]**

     - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_012: [** If the `item_dispose_func` passed to `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` is not `NULL` and the `state` of the index is `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)` shall call `item_dispose_func` with a pointer to the item of the index. **]**

   - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_156: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)` shall call `free` with the `items` of the page record. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_225: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)` shall call `srw_lock_ll_deinit` with the `lock` of the page record. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_217: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_DISPOSE(T)` shall call `free` with the `states`. **]**

### THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)

```c
THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_RESULT THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)(THREAD_SAFE_PAGED_SPARSE_ARRAY(T) paged_sparse_array, uint64_t index, T* item);
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` allocates the element at `index` and copies `item` into it, allocating the items of its page if they are not allocated.

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_157: [** If `paged_sparse_array` is `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_158: [** If `item` is `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_159: [** If `index` is greater than or equal to `max_size`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_INVALID_ARGS`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_166: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `interlocked_compare_exchange` to change the `state` of `index` from `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE` to `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_218: [** If the `state` of `index` was not `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ALREADY_ALLOCATED`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_226: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `srw_lock_ll_acquire_shared` with the `lock` of the page of `index`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_227: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `interlocked_compare_exchange_pointer` with the `items` of the page, `NULL` as the exchange value and `NULL` as the comparand, to read the `items`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_161: [** If the `items` are `NULL`: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_219: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `malloc_2` to allocate `page_size` items. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_228: [** If `malloc_2` fails: **]**

   - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_238: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `srw_lock_ll_release_shared` with the `lock` of the page. **]**

   - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_239: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `interlocked_exchange` to set the `state` of `index` to `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE`. **]**

   - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_240: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_ERROR`. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_164: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `interlocked_compare_exchange_pointer` to set the `items` of the page to the allocated items if they are `NULL`. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_165: [** If the `items` of the page were not `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `free` with the allocated items. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_229: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `interlocked_increment` to add `1` to the `allocated_count` of the page. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_230: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `srw_lock_ll_release_shared` with the `lock` of the page. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_113: [** If the `item_copy_func` passed to `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` is not `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `item_copy_func` with a pointer to the item of `index` as `dst` and `item` as `src`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_114: [** Otherwise, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall copy `item` to the item of `index`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_168: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall call `interlocked_exchange` to set the `state` of `index` to `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_169: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE(T)` shall succeed and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_ALLOCATE_OK`. **]**

### THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)

```c
void THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)(THREAD_SAFE_PAGED_SPARSE_ARRAY(T) paged_sparse_array, uint64_t index);
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` releases the element at `index` and disposes its item.

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_054: [** If `paged_sparse_array` is `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall return. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_055: [** If `index` is greater than or equal to `max_size`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall return. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_206: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_compare_exchange_pointer` with the `items` of the page of `index`, `NULL` as the exchange value and `NULL` as the comparand, to read the `items`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_207: [** If the `items` are `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall return. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_241: [** Until `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` changes the `state` of `index` from `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED` plus a copy call count to `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING` plus the same copy call count: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_242: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_compare_exchange` to change the `state` of `index` to `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING` plus the copy call count of the expected `state`, passing `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED` as the expected `state` the first time and the `state` that `interlocked_compare_exchange` last returned after that. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_210: [** If the `state` that `interlocked_compare_exchange` returned is `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING` or `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING` plus a copy call count, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall return. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_243: [** While the `state` of `index` is `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING` plus a copy call count that is not `0`: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_188: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `wait_on_address` with the `state` of `index`, the `state` that it last read and `UINT32_MAX`. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_250: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_add` with the `state` of `index` and `0` to read the `state`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_244: [** If the `item_dispose_func` passed to `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` is not `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `item_dispose_func` with a pointer to the item of `index`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_245: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_exchange` to set the `state` of `index` to `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_231: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_decrement` to subtract `1` from the `allocated_count` of the page of `index`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_232: [** If the `allocated_count` of the page is then `0`: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_233: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `srw_lock_ll_acquire_exclusive` with the `lock` of the page. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_234: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_add` with the `allocated_count` of the page and `0` to read the `allocated_count`. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_235: [** If the `allocated_count` that `interlocked_add` returned is `0`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `interlocked_exchange_pointer` to set the `items` of the page to `NULL`. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_236: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `srw_lock_ll_release_exclusive` with the `lock` of the page. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_237: [** If the `items` that `interlocked_exchange_pointer` returned are not `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_RELEASE(T)` shall call `free` with them. **]**

### THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)

```c
THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_RESULT THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)(THREAD_SAFE_PAGED_SPARSE_ARRAY(T) paged_sparse_array, uint64_t index, T* item);
```

`THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` copies the item of the element at `index` to `item`.

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_170: [** If `paged_sparse_array` is `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_171: [** If `item` is `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_172: [** If `index` is greater than or equal to `max_size`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_INVALID_ARGS`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_175: [** Until `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` adds `1` to the copy call count in the `state` of `index`: **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_177: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall call `interlocked_compare_exchange` to add `1` to the copy call count in the `state` of `index`, passing `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATED` as the expected `state` the first time and the `state` that `interlocked_compare_exchange` last returned after that. **]**

 - **SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_221: [** If the `state` that `interlocked_compare_exchange` returned is `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_FREE`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_ALLOCATING` or `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING` plus a copy call count, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall fail and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_NOT_ALLOCATED`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_126: [** If the `item_copy_func` passed to `THREAD_SAFE_PAGED_SPARSE_ARRAY_CREATE(T)` is not `NULL`, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall call `item_copy_func` with `item` as `dst` and a pointer to the item of `index` as `src`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_127: [** Otherwise, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall copy the item of `index` to `item`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_178: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall call `interlocked_decrement` to subtract `1` from the copy call count in the `state` of `index`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_246: [** If the `state` of `index` is then `THREAD_SAFE_PAGED_SPARSE_ARRAY_STATE_RELEASING` with no copy calls, `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall call `wake_by_address_all` with the `state` of `index`. **]**

**SRS_THREAD_SAFE_PAGED_SPARSE_ARRAY_09_181: [** `THREAD_SAFE_PAGED_SPARSE_ARRAY_ACQUIRE_ITEM(T)` shall succeed and return `THREAD_SAFE_PAGED_SPARSE_ARRAY_GET_OK`. **]**
