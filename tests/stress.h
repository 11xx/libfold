/* Shared by the parts of tests/stress.c. */
#ifndef FOLD_TESTS_STRESS_H
#define FOLD_TESTS_STRESS_H

#include "check.h"

typedef enum call_kind {
    CALL_PRIMARY,
    CALL_TEXT,
    CALL_NFC,
    CALL_SEGMENTS,
    CALL_ALL,
    CALL_CENSUS,
    CALL_TOKENS,
} call_kind;

typedef struct stress_call {
    call_kind kind;
    uint32_t kinds; /* For CALL_TOKENS. */
    const fold_options *options;
} stress_call;

size_t stress_allocations(const stress_call *call, const fold_tables *t, const char *text, size_t len, bool can_realloc,
                          size_t most);
/* Check a call's result: letters in UTF-8, positions within the text. */
void stress_check(const stress_call *call, const fold_tables *t, const char *text, size_t len);
void stress_tables(uint64_t seed, size_t count, bool verbose);
void stress_cut_tables(void);
/* A copy of the shipped tables at an odd address, in a block that ends where they do. Freed with stress_unload. */
const fold_tables *stress_load(void);
void stress_unload(const fold_tables *t);
void stress_texts(void);
void stress_growth(size_t small);
const char *stress_panel(size_t index);
size_t stress_panel_count(void);
/* A line of tests/fold_cases.tsv, without its expected readings. Any number names one. */
const char *stress_corpus(size_t number, size_t *len);

/* Repeat a text up to a number of bytes, with a space between the copies or without one. The caller frees it. */
char *stress_repeat(const char *text, size_t len, size_t most, bool spaced, size_t *out_len);

#endif
