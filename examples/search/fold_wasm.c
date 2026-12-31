/* The calls of libfold that search.js needs, for a page with no other WebAssembly. JavaScript writes text at
 * search_input and reads what a call returns, which lasts until the next call. */
#include "fold.h"

enum {
    PAGE = 65536,
    MOST_PAGES = 4096, /* 256 MiB. */
};

extern unsigned char __heap_base;

unsigned char *search_input(size_t len);
const fold_token_list *search_tokens(size_t len, uint32_t kinds);
const fold_convention_set *search_convention(size_t len);
const fold_match_cutoffs *search_links(size_t len);
const int32_t *search_scores(size_t len, size_t typed, size_t count);

static fold_token_list tokens;
static fold_convention_set convention;
static fold_match_cutoffs cutoffs;
static const fold_links *links;
static unsigned char *heap = &__heap_base; /* The links stay below it. */

static size_t heap_size(void) {
    return __builtin_wasm_memory_size(0) * PAGE - (size_t)heap;
}

static bool grow(size_t bytes) {
    size_t pages = bytes / PAGE + 1;
    return __builtin_wasm_memory_size(0) + pages <= MOST_PAGES && __builtin_wasm_memory_grow(0, pages) != SIZE_MAX;
}

/* Room for len bytes of text, or NULL. */
unsigned char *search_input(size_t len) {
    return len < heap_size() || grow(len) ? heap : NULL;
}

/* The tokens of the text at search_input, or NULL when it needs more than the most memory. */
const fold_token_list *search_tokens(size_t len, uint32_t kinds) {
    for (;;) {
        fold_arena arena = {0};
        fold_allocator alloc = fold_arena_allocator(&arena, heap + len, heap_size() - len);
        fold_status status = fold_tokens(NULL, &alloc, (const char *)heap, len, kinds, NULL, &tokens);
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
    return fold_conventions_find(NULL, (const char *)heap, len, &convention) == FOLD_OK ? &convention : NULL;
}

/* Keep the links file at search_input for search_scores. The cutoffs for people, or NULL when it is no links file. */
const fold_match_cutoffs *search_links(size_t len) {
    size_t align = fold_links_storage_align();
    size_t at = (len + (size_t)heap + align - 1) / align * align - (size_t)heap;
    size_t end = at + fold_links_storage_size();
    if (end >= heap_size() && !grow(end)) {
        return NULL;
    }
    const fold_links *found = NULL;
    if (fold_links_from_memory(heap, len, heap + at, end - at, &found) != FOLD_OK ||
        fold_links_cutoffs(found, "people", 6, &cutoffs) != FOLD_OK) {
        return NULL;
    }
    links = found;
    heap += (end + 15) / 16 * 16;
    return &cutoffs;
}

/* Prepare the text of a line, which begins with the code of its language and a space, and step to the next line. */
static fold_status prepare_line(const char **line, const char *end, const fold_allocator *alloc,
                                fold_match_name **name) {
    const char *text = *line;
    const char *stop = text;
    while (*text != ' ') {
        text++;
    }
    while (stop < end && *stop != '\n') {
        stop++;
    }
    const char *code = *line;
    *line = stop + 1;
    *name = NULL;
    fold_status status = fold_match_prepare_text(links, NULL, alloc, code, (size_t)(text - code), text + 1,
                                                 (size_t)(stop - text - 1), name);
    return status == FOLD_INVALID_ARGUMENT ? FOLD_OK : status; /* The links do not know the language. */
}

static fold_status score_lines(size_t len, size_t typed, size_t count, fold_arena *arena, int32_t **scores) {
    const char *line = (const char *)heap;
    const char *end = line + len;
    fold_allocator alloc = fold_arena_allocator(arena, heap + len, heap_size() - len);
    fold_match_name **names = alloc.alloc(alloc.user, (typed + 1) * sizeof *names, sizeof *names);
    int32_t *best = alloc.alloc(alloc.user, (count + 1) * sizeof *best, sizeof *best);
    fold_status status = names != NULL && best != NULL ? FOLD_OK : FOLD_NO_MEMORY;
    for (size_t i = 0; i < typed && status == FOLD_OK; i++) {
        status = prepare_line(&line, end, &alloc, &names[i]);
    }
    size_t kept = arena->offset;
    for (size_t i = 0; i < count && status == FOLD_OK; i++) {
        fold_match_name *name = NULL;
        best[i] = INT32_MIN;
        status = prepare_line(&line, end, &alloc, &name);
        for (size_t j = 0; j < typed && status == FOLD_OK && name != NULL; j++) {
            fold_match match;
            if (names[j] != NULL) {
                status = fold_match_compare(&alloc, names[j], name, &match);
                best[i] = status == FOLD_OK && match.score > best[i] ? match.score : best[i];
            }
        }
        arena->offset = kept;
    }
    *scores = best;
    return status;
}

/* The best score of each name with the typed text. The lines at search_input are the text in each language to try, then
 * the names. NULL when they need more than the most memory. */
const int32_t *search_scores(size_t len, size_t typed, size_t count) {
    for (;;) {
        fold_arena arena = {0};
        int32_t *scores = NULL;
        fold_status status = score_lines(len, typed, count, &arena, &scores);
        if (status == FOLD_OK) {
            return scores;
        }
        if (status != FOLD_NO_MEMORY || !grow(heap_size() + PAGE)) {
            return NULL;
        }
    }
}
