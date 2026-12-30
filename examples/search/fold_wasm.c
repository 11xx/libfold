/* The calls of libfold that search.js needs, for a page with no other WebAssembly. JavaScript writes text at
 * search_input and reads the list search_tokens returns, which lasts until the next call. */
#include "fold.h"

enum {
    PAGE = 65536,
    MOST_PAGES = 4096, /* 256 MiB. */
};

extern unsigned char __heap_base;

unsigned char *search_input(size_t len);
const fold_token_list *search_tokens(size_t len, uint32_t kinds);
const fold_convention_set *search_convention(size_t len);

static fold_token_list tokens;
static fold_convention_set convention;

static size_t heap_size(void) {
    return __builtin_wasm_memory_size(0) * PAGE - (size_t)&__heap_base;
}

static bool grow(size_t bytes) {
    size_t pages = bytes / PAGE + 1;
    return __builtin_wasm_memory_size(0) + pages <= MOST_PAGES && __builtin_wasm_memory_grow(0, pages) != SIZE_MAX;
}

/* Room for len bytes of text, or NULL. */
unsigned char *search_input(size_t len) {
    return len < heap_size() || grow(len) ? &__heap_base : NULL;
}

/* The tokens of the text at search_input, or NULL when it needs more than the most memory. */
const fold_token_list *search_tokens(size_t len, uint32_t kinds) {
    for (;;) {
        fold_arena arena = {0};
        fold_allocator alloc = fold_arena_allocator(&arena, &__heap_base + len, heap_size() - len);
        fold_status status = fold_tokens(NULL, &alloc, (const char *)&__heap_base, len, kinds, NULL, &tokens);
        if (status == FOLD_OK) {
            return &tokens;
        }
        if (status != FOLD_NO_MEMORY || !grow(heap_size() + PAGE)) {
            return NULL;
        }
    }
}

/* The convention with the name at search_input, or NULL. */
const fold_convention_set *search_convention(size_t len) {
    convention = (fold_convention_set){{0, 0, 0, 0}};
    return fold_conventions_find(NULL, (const char *)&__heap_base, len, &convention) == FOLD_OK ? &convention : NULL;
}
