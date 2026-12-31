/* Shared by the C tests. */
#ifndef FOLD_TESTS_CHECK_H
#define FOLD_TESTS_CHECK_H

#include "fold.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FOLD_CASES_PATH
#define FOLD_CASES_PATH "tests/fold_cases.tsv"
#endif

static inline void fail_at(const char *file, int line, const char *expr, const char *detail) {
    if (detail != NULL) {
        fprintf(stderr, "FAIL %s:%d: %s (%s)\n", file, line, expr, detail);
    } else {
        fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
    exit(1);
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fail_at(__FILE__, __LINE__, #cond, NULL);                                                                  \
        }                                                                                                              \
    } while (0)

#define CHECK_MSG(cond, msg)                                                                                           \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fail_at(__FILE__, __LINE__, #cond, (msg));                                                                 \
        }                                                                                                              \
    } while (0)

static inline bool has_token(const char *tokens, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    size_t pos = 0;
    while (pos < len) {
        while (pos < len && tokens[pos] == ' ') {
            pos++;
        }
        size_t start = pos;
        while (pos < len && tokens[pos] != ' ') {
            pos++;
        }
        if (pos - start == nlen && memcmp(tokens + start, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

/* The letters of every token, separated by spaces. Free with fold_result_free. */
static inline fold_status token_text(const fold_tables *tables, const char *text, size_t len, uint32_t kinds,
                                     const fold_options *options, fold_result *out) {
    fold_token_list list = {0};
    fold_status st = fold_tokens(tables, NULL, text, len, kinds, options, &list);
    if (st != FOLD_OK) {
        return st;
    }
    size_t size = list.count + 1;
    for (size_t i = 0; i < list.count; i++) {
        size += list.items[i].text_len;
    }
    char *joined = malloc(size);
    CHECK(joined != NULL);
    size_t at = 0;
    for (size_t i = 0; i < list.count; i++) {
        if (i > 0) {
            joined[at++] = ' ';
        }
        memcpy(joined + at, list.text + list.items[i].text, list.items[i].text_len);
        at += list.items[i].text_len;
    }
    joined[at] = '\0';
    fold_tokens_free(NULL, &list);
    *out = (fold_result){.text = joined, .text_len = at, .text_cap = size};
    return FOLD_OK;
}

void test_tokens(void); /* test_tokens.c */
void test_match(void); /* test_match.c */
void test_links(void); /* test_links.c */

#endif
