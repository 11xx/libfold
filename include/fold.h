/*
 * libfold: freestanding C11 universal text-folding, transliteration, and
 * tokenization library. Released into the public domain under The Unlicense.
 *
 * Standing API defaults:
 * - Encoding: all text inputs and outputs are UTF-8 (const char * + byte len).
 *   Invalid UTF-8 byte sequences decode lossily as U+FFFD during folding.
 *   Lengths are in bytes unless named *_scalars or src_index_len (Unicode
 *   scalar counts). Output text buffers are always NUL-terminated.
 * - Tables: pass NULL for tables to use the compiled-in .rodata tables.
 *   A fold_tables instance loaded by fold_tables_from_memory borrows its input
 *   byte buffer for the lifetime of the tables instance and is immutable.
 * - Ownership and allocation: pass NULL for alloc to use the hosted libc
 *   allocator (unavailable when built with FOLD_FREESTANDING). In freestanding
 *   builds, pass a caller allocator or fold_arena_allocator(). Free results
 *   with fold_result_free() or fold_all_free() using the same allocator.
 * - Out-parameters: must be non-NULL and are left unchanged on failure.
 * - Thread safety: all functions are reentrant and hold no mutable global
 *   state. Immutable fold_tables instances may be shared across threads.
 */

#ifndef FOLD_H
#define FOLD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef FOLD_API
#if defined(__GNUC__) && !defined(__wasm__)
#define FOLD_API __attribute__((visibility("default")))
#else
#define FOLD_API
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define FOLD_SEGMENT_SEPARATOR '\x1F'

#define FOLD_FTS_DEFAULT UINT32_C(0)
#define FOLD_FTS_SURFACE_ONLY (UINT32_C(1) << 0)
#define FOLD_FTS_FOLDED_ONLY (UINT32_C(1) << 1)
#define FOLD_FTS_NO_ALTERNATES (UINT32_C(1) << 2)

#define FOLD_PROFILE_FULL (UINT32_C(1) << 0)
#define FOLD_PROFILE_UNLICENSE_CORE (UINT32_C(1) << 1)

typedef enum fold_status {
    FOLD_OK = 0,
    FOLD_INVALID_ARGUMENT = 1,
    FOLD_INVALID_TABLES = 2,
    FOLD_NO_ALLOCATOR = 3,
    FOLD_NO_MEMORY = 4,
    FOLD_CAPACITY = 5,
    FOLD_OVERFLOW = 6,
} fold_status;

typedef struct fold_tables fold_tables;

typedef struct fold_allocator {
    void *(*alloc)(void *user, size_t size, size_t align);
    void *(*realloc)(void *user, void *ptr, size_t old_size, size_t new_size, size_t align);
    void (*free)(void *user, void *ptr, size_t old_size, size_t align);
    void *user;
} fold_allocator;

typedef struct fold_arena {
    unsigned char *buffer;
    size_t capacity;
    size_t offset;
} fold_arena;

typedef struct fold_result {
    char *text;
    size_t text_len;
    size_t text_cap;
    uint32_t *src_index;
    size_t src_index_len;
    size_t src_index_cap;
} fold_result;

typedef struct fold_all_result {
    fold_result *items;
    size_t count;
    size_t capacity;
} fold_all_result;

typedef struct fold_census_info {
    uint32_t positions;
    uint64_t product;
    uint32_t variants;
    bool capped;
    size_t alternate_scalars;
} fold_census_info;

FOLD_API uint32_t fold_version(void);
FOLD_API uint32_t fold_cache_signature(const fold_tables *tables);
FOLD_API uint32_t fold_tables_profile_flags(const fold_tables *tables);

FOLD_API const fold_tables *fold_tables_default(void);
FOLD_API size_t fold_tables_storage_size(void);
FOLD_API size_t fold_tables_storage_align(void);

/* Validate an MZFT v3 byte buffer into caller storage; borrows data. An accepted buffer is safe to fold with.
 * Whether its readings make sense is the generator's responsibility. */
FOLD_API fold_status fold_tables_from_memory(const unsigned char *data, size_t size, void *storage, size_t storage_size,
                                             const fold_tables **out);

/* Initialize a freestanding bump allocator over caller-supplied storage. */
FOLD_API fold_allocator fold_arena_allocator(fold_arena *arena, unsigned char *buffer, size_t capacity);
FOLD_API void fold_arena_reset(fold_arena *arena);

/* Primary fold with Unicode scalar source-index highlight map. */
FOLD_API fold_status fold_primary(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                  size_t src_len, fold_result *out);

/* Primary fold without source-index map (query-side hot path). */
FOLD_API fold_status fold_text(const fold_tables *tables, const fold_allocator *alloc, const char *src, size_t src_len,
                               fold_result *out);

/* Primary fold followed by distinct alternate readings joined by U+001F. At most 128 readings are returned, so
 * long ambiguous text gets a selection of its combinations. */
FOLD_API fold_status fold_segments(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                   size_t src_len, fold_result *out);

/* The readings fold_segments returns, each with a scalar source-index map, primary first. */
FOLD_API fold_status fold_all(const fold_tables *tables, const fold_allocator *alloc, const char *src, size_t src_len,
                              fold_all_result *out);

/* Space-delimited FTS5 tokens, each once: they show that a word occurs, not how often or next to what.
 * FOLD_FTS_SURFACE_ONLY keeps every occurrence and needs an index built the same way. A default index also
 * answers FOLD_FTS_FOLDED_ONLY queries, and either kind of query may add FOLD_FTS_NO_ALTERNATES. */
FOLD_API fold_status fold_fts_tokens(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                     size_t src_len, uint32_t flags, fold_result *out);

/* Count Han polyphone positions, product, variants, and alternate length. */
FOLD_API fold_status fold_census(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                 size_t src_len, fold_census_info *out);

/* Freestanding UAX #15 NFC normalization using the table Unicode version. */
FOLD_API fold_status fold_normalize_nfc(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                        size_t src_len, fold_result *out);

FOLD_API void fold_result_free(const fold_allocator *alloc, fold_result *res);
FOLD_API void fold_all_free(const fold_allocator *alloc, fold_all_result *res);

#ifdef __cplusplus
}
#endif

#endif
