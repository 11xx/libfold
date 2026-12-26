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
 *   with fold_result_free(), fold_all_free() or fold_tokens_free(), using the
 *   same allocator.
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

/* What a token is. One token can be several: 京 is both as written and the primary fold. */
#define FOLD_TOKEN_SURFACE (UINT32_C(1) << 0) /* As written, in NFC. */
#define FOLD_TOKEN_CHARACTER (UINT32_C(1) << 1) /* As written, and one character of a script without spaces. */
#define FOLD_TOKEN_FOLD (UINT32_C(1) << 2) /* In the primary fold. */
#define FOLD_TOKEN_READING (UINT32_C(1) << 3) /* In an alternate reading. */
#define FOLD_TOKEN_JOINED (UINT32_C(1) << 4) /* Several words without the break between them: wangfei. */
#define FOLD_TOKEN_SILENT (UINT32_C(1) << 5) /* Text that is read as nothing. Has no letters. */
/* Of a script that leaves out the spaces between words always or at times, so a break found there says little. Marked
 * wherever it applies, and not a kind to ask for. */
#define FOLD_TOKEN_UNSPACED (UINT32_C(1) << 6)
/* A written break stands before it: a space or punctuation, and not just an apostrophe. Every token that starts at the
 * same place agrees. Marked wherever it applies, and not a kind to ask for. */
#define FOLD_TOKEN_BREAK (UINT32_C(1) << 7)

/* What an index needs for every way to look for a text. */
#define FOLD_TOKENS_INDEX (FOLD_TOKEN_CHARACTER | FOLD_TOKEN_FOLD | FOLD_TOKEN_READING | FOLD_TOKEN_JOINED)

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

enum {
    FOLD_MAX_CONVENTIONS = 256,
};

/* A set of conventions by id. */
typedef struct fold_convention_set {
    uint64_t bits[FOLD_MAX_CONVENTIONS / 64];
} fold_convention_set;

/* One named way to spell a script in Latin letters. An id keeps its meaning in every version. The strings belong to
 * the tables, live as long as they do, and have no terminating NUL; languages holds ISO 639 codes and spaces. */
typedef struct fold_convention {
    uint32_t id;
    bool is_expansion; /* A spelling people type although it does not follow the letter, such as miller for Müller. */
    const char *name;
    size_t name_len;
    const char *languages;
    size_t languages_len;
    const char *summary;
    size_t summary_len;
} fold_convention;

typedef struct fold_options {
    /* Which alternate readings to produce: NULL for every one, an empty set for none. Conventions that serve the same
     * script variant combine, so German and Nordic together also give a text that uses letters of both. */
    const fold_convention_set *conventions;
    uint64_t reserved[3]; /* Zero, or the call fails. */
} fold_options;

typedef struct fold_result {
    char *text;
    size_t text_len;
    size_t text_cap;
    uint32_t *src_index;
    size_t src_index_len;
    size_t src_index_cap;
    fold_convention_set conventions; /* What this reading uses; empty for the primary fold. */
} fold_result;

typedef struct fold_all_result {
    fold_result *items;
    size_t count;
    size_t capacity;
} fold_all_result;

/* A word of a text in one spelling. from and to number the places between words in text order. One token can come
 * after another only when its from is the other's to, so tokens that no reading has side by side never line up.
 * Tokens with equal from and to are spellings of the same words. */
typedef struct fold_token {
    uint32_t text; /* Offset of the letters in the list's text. They have no terminating NUL. */
    uint32_t text_len;
    uint32_t begin; /* What it was read from, in Unicode scalars and in bytes, end exclusive. */
    uint32_t end;
    uint32_t byte_begin;
    uint32_t byte_end;
    uint32_t from;
    uint32_t to;
    uint32_t kind; /* FOLD_TOKEN_* */
    uint32_t conventions; /* See fold_token_conventions. */
    uint64_t styles[2]; /* See fold_styles_agree. */
} fold_token;

/* Every token of a text, sorted by from; the primary fold comes first among equals. */
typedef struct fold_token_list {
    char *text;
    size_t text_len;
    size_t text_cap;
    fold_token *items;
    size_t count;
    size_t capacity;
    fold_convention_set *conventions;
    size_t convention_count;
    size_t convention_cap;
    uint32_t last; /* The place after the last word. */
    bool complete; /* False when a word had so many spellings, joined ones included, that some were left out. */
    bool ends_in_break; /* Whether a written break follows the last word. */
} fold_token_list;

typedef struct fold_census_info {
    uint32_t positions;
    uint64_t product;
    uint32_t variants;
    bool capped;
    size_t alternate_scalars;
} fold_census_info;

FOLD_API uint32_t fold_version(void);
/* Changes whenever a function can return different bytes for the same input and options. Store it beside saved
 * output. fold_version covers the engine alone. 0 when the options or tables are invalid. */
FOLD_API uint64_t fold_cache_signature(const fold_tables *tables, const fold_options *options);
FOLD_API uint32_t fold_tables_profile_flags(const fold_tables *tables);

FOLD_API const fold_tables *fold_tables_default(void);
FOLD_API size_t fold_tables_storage_size(void);
FOLD_API size_t fold_tables_storage_align(void);

/* Validate an MZFT byte buffer into caller storage; borrows data. An accepted buffer is safe to fold with.
 * Whether its readings make sense is the generator's responsibility. */
FOLD_API fold_status fold_tables_from_memory(const unsigned char *data, size_t size, void *storage, size_t storage_size,
                                             const fold_tables **out);

static inline bool fold_conventions_has(const fold_convention_set *set, uint32_t id) {
    return id < FOLD_MAX_CONVENTIONS && ((set->bits[id / 64u] >> (id % 64u)) & 1u) != 0u;
}

static inline void fold_conventions_add(fold_convention_set *set, uint32_t id) {
    if (id < FOLD_MAX_CONVENTIONS) {
        set->bits[id / 64u] |= UINT64_C(1) << (id % 64u);
    }
}

static inline void fold_conventions_remove(fold_convention_set *set, uint32_t id) {
    if (id < FOLD_MAX_CONVENTIONS) {
        set->bits[id / 64u] &= ~(UINT64_C(1) << (id % 64u));
    }
}

static inline bool fold_conventions_is_empty(const fold_convention_set *set) {
    return (set->bits[0] | set->bits[1] | set->bits[2] | set->bits[3]) == 0u;
}

static inline fold_convention_set fold_conventions_all(void) {
    fold_convention_set all = {{UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX}};
    return all;
}

/* Tokens belong to one coherent reading when they line up and the bitwise AND of their styles still agrees: each
 * script then has a style that all of them allow. Müller Müller has mueller mueller, but mueller muller mixes two. */
static inline bool fold_styles_agree(const uint64_t styles[2]) {
    uint64_t low = styles[0] | styles[0] >> 1;
    uint64_t high = styles[1] | styles[1] >> 1;
    low |= low >> 2;
    high |= high >> 2;
    return (low & high & UINT64_C(0x1111111111111111)) == UINT64_C(0x1111111111111111);
}

/* The conventions a token's spelling uses; empty for the primary fold. */
static inline fold_convention_set fold_token_conventions(const fold_token_list *list, const fold_token *token) {
    fold_convention_set none = {{0, 0, 0, 0}};
    return token->conventions > 0u ? list->conventions[token->conventions - 1u] : none;
}

/* The conventions the tables hold, in order of id. */
FOLD_API size_t fold_convention_count(const fold_tables *tables);
FOLD_API fold_status fold_convention_at(const fold_tables *tables, size_t index, fold_convention *out);

/* Add to set the convention with this name (latin-german), or every convention that serves this language (pt), both
 * in lower case. FOLD_INVALID_ARGUMENT, with set unchanged, when there is none. */
FOLD_API fold_status fold_conventions_find(const fold_tables *tables, const char *key, size_t len,
                                           fold_convention_set *set);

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
                                   size_t src_len, const fold_options *options, fold_result *out);

/* The readings fold_segments returns, each with a scalar source-index map and the conventions it uses, primary
 * first. A text that two script variants spell alike is listed once, under the first of them. A letter that several
 * chosen Latin conventions spell alike credits each. */
FOLD_API fold_status fold_all(const fold_tables *tables, const fold_allocator *alloc, const char *src, size_t src_len,
                              const fold_options *options, fold_all_result *out);

/* The words of a text for a search index, of the kinds asked for. Joined and silent tokens also need the kind they
 * belong to. Every alternate appears however long the text is, unlike in fold_all. See docs/search.md. */
FOLD_API fold_status fold_tokens(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                 size_t src_len, uint32_t kinds, const fold_options *options, fold_token_list *out);

/* Count Han polyphone positions, product, variants, and alternate length. */
FOLD_API fold_status fold_census(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                 size_t src_len, fold_census_info *out);

/* Freestanding UAX #15 NFC normalization using the table Unicode version. */
FOLD_API fold_status fold_normalize_nfc(const fold_tables *tables, const fold_allocator *alloc, const char *src,
                                        size_t src_len, fold_result *out);

FOLD_API void fold_result_free(const fold_allocator *alloc, fold_result *res);
FOLD_API void fold_all_free(const fold_allocator *alloc, fold_all_result *res);
FOLD_API void fold_tokens_free(const fold_allocator *alloc, fold_token_list *list);

#ifdef __cplusplus
}
#endif

#endif
