/* A links file and the library in one WebAssembly module, without any import. */
#include "fold.h"

#include <stdalign.h>

static alignas(16) unsigned char heap[1 << 20];
static alignas(16) unsigned char storage[256];

int wasm_run_smoke(void);

static size_t length(const char *text) {
    size_t len = 0;
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

int wasm_run_smoke(void) {
    static const char ru[] = "Шостакович";
    static const char ja[] = "ショスタコーヴィチ";
    fold_arena arena = {0};
    fold_allocator alloc = fold_arena_allocator(&arena, heap, sizeof heap);
    size_t size;
    const unsigned char *data = fold_links_data(&size);
    const fold_links *links = NULL;
    if (fold_links_from_memory(data, size, storage, sizeof storage, &links) != FOLD_OK) {
        return 1;
    }
    fold_match_name *a = NULL;
    fold_match_name *b = NULL;
    fold_match match;
    fold_match_cutoffs cutoffs;
    if (fold_match_prepare_text(links, NULL, &alloc, "ru", 2, ru, length(ru), &a) != FOLD_OK ||
        fold_match_prepare_text(links, NULL, &alloc, "ja", 2, ja, length(ja), &b) != FOLD_OK ||
        fold_match_compare(&alloc, a, b, &match) != FOLD_OK ||
        fold_links_cutoffs(links, "people", 6, &cutoffs) != FOLD_OK) {
        return 2;
    }
    /* The score that match_cases.tsv has for this pair. */
    return match.score == 783 && match.complete ? 0 : 3;
}
