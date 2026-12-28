#include "fold.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static _Alignas(16) unsigned char wasm_arena_buf[524288];
static _Alignas(16) unsigned char wasm_tables_storage[4096];

static size_t cstr_len(const char *s) {
    size_t n = 0;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static bool str_eq(const char *a, size_t a_len, const char *b) {
    size_t b_len = cstr_len(b);
    if (a_len != b_len) {
        return false;
    }
    for (size_t i = 0; i < a_len; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static int32_t check_fold_ops(const fold_allocator *alloc) {
    fold_result res = {0};

    const char *cafe = "Caf\xC3\xA9 \xC3\x9F";
    if (fold_text(NULL, alloc, cafe, cstr_len(cafe), &res) != FOLD_OK) {
        return 10;
    }
    if (!str_eq(res.text, res.text_len, "cafe ss")) {
        return 11;
    }
    fold_result_free(alloc, &res);

    const char *sharp = "a\xC3\x9F"
                        "b";
    if (fold_primary(NULL, alloc, sharp, cstr_len(sharp), &res) != FOLD_OK) {
        return 12;
    }
    if (!str_eq(res.text, res.text_len, "assb") || res.src_index_len != 4u || res.src_index[0] != 0u ||
        res.src_index[1] != 1u || res.src_index[2] != 1u || res.src_index[3] != 2u) {
        return 13;
    }
    fold_result_free(alloc, &res);

    const char *muller = "M\xC3\xBC"
                         "ller";
    fold_convention_set defaults = fold_conventions_default(NULL);
    fold_options options = {.conventions = &defaults};
    fold_convention first;
    if (fold_convention_at(NULL, 0, &first) != FOLD_OK || !first.is_default ||
        !fold_conventions_has(&defaults, first.id) ||
        fold_cache_signature(NULL, &options) != fold_cache_signature(NULL, NULL)) {
        return 99;
    }
    bool complete = false;
    if (fold_segments(NULL, alloc, muller, cstr_len(muller), &options, &complete, &res) != FOLD_OK || !complete) {
        return 14;
    }
    if (!str_eq(res.text, res.text_len, "muller\x1Fmueller\x1Fmiller")) {
        return 15;
    }
    fold_result_free(alloc, &res);

    const char *music = "\xE9\x9F\xB3\xE4\xB9\x90";
    fold_token_list list;
    if (fold_tokens(NULL, alloc, music, cstr_len(music), FOLD_TOKENS_INDEX | FOLD_TOKEN_SOUND, NULL, &list) !=
        FOLD_OK) {
        return 16;
    }
    bool has_joined = false;
    bool has_key = false;
    for (size_t i = 0; i < list.count; i++) {
        const fold_token *token = &list.items[i];
        if (token->styles > list.style_count) {
            return 97;
        }
        fold_style_set styles = fold_token_styles(&list, token);
        if (!fold_styles_agree(fold_styles_intersect(styles, styles))) {
            return 98;
        }
        has_key = has_key ||
                  ((token->kind & (FOLD_TOKEN_SOUND | FOLD_TOKEN_JOINED)) == (FOLD_TOKEN_SOUND | FOLD_TOKEN_JOINED) &&
                   str_eq(list.text + token->text, token->text_len, "~YANA"));
        has_joined = has_joined || (token->from == 0 && token->to == list.last &&
                                    str_eq(list.text + token->text, token->text_len, "yinyue"));
    }
    if (!has_joined || !has_key || !list.complete) {
        return 17;
    }
    fold_tokens_free(alloc, &list);

    const char *nfd = "e\xCC\x81";
    if (fold_normalize_nfc(NULL, alloc, nfd, cstr_len(nfd), &res) != FOLD_OK) {
        return 18;
    }
    if (!str_eq(res.text, res.text_len, "\xC3\xA9")) {
        return 19;
    }
    fold_result_free(alloc, &res);
    return 0;
}

static int32_t check_tables_validation(void) {
    size_t need = fold_tables_storage_size();
    if (need == 0u || need > sizeof wasm_tables_storage) {
        return 30;
    }

    const fold_tables *sentinel = fold_tables_default();
    const fold_tables *out = sentinel;
    const unsigned char bad_magic[16] = {'B', 'A', 'D', '!', 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (fold_tables_from_memory(bad_magic, sizeof bad_magic, wasm_tables_storage, need, &out) != FOLD_INVALID_TABLES) {
        return 31;
    }
    if (out != sentinel) {
        return 32;
    }

    const unsigned char bad_ver[16] = {'M', 'Z', 'F', 'T', 99, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (fold_tables_from_memory(bad_ver, sizeof bad_ver, wasm_tables_storage, need, &out) != FOLD_INVALID_TABLES) {
        return 33;
    }
    if (out != sentinel) {
        return 34;
    }

    if (fold_tables_from_memory(bad_ver, 4u, wasm_tables_storage, need, &out) != FOLD_INVALID_TABLES) {
        return 35;
    }
    return 0;
}

int32_t wasm_run_smoke(void);

int32_t wasm_run_smoke(void) {
    if (fold_version() == 0u || fold_cache_signature(NULL, NULL) == 0u || fold_tables_profile_flags(NULL) == 0u) {
        return 1;
    }

    fold_result no_alloc_res = {0};
    if (fold_text(NULL, NULL, "abc", 3u, &no_alloc_res) != FOLD_NO_ALLOCATOR) {
        return 2;
    }

    fold_arena arena = {0};
    fold_allocator alloc = fold_arena_allocator(&arena, wasm_arena_buf, sizeof wasm_arena_buf);
    int32_t rc = check_fold_ops(&alloc);
    if (rc != 0) {
        return rc;
    }

    fold_arena_reset(&arena);
    if (arena.offset != 0u) {
        return 20;
    }

    const char *tokyo = "\xE6\x9D\xB1\xE4\xBA\xAC";
    fold_result res = {0};
    if (fold_text(NULL, &alloc, tokyo, cstr_len(tokyo), &res) != FOLD_OK) {
        return 21;
    }
    if (!str_eq(res.text, res.text_len, "\xE4\xB8\x9C\xE4\xBA\xAC")) {
        return 22;
    }
    fold_result_free(&alloc, &res);

    return check_tables_validation();
}
