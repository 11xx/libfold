#include "fold_links.h"

/* Turn the readings of a text into the letters that links know, and make a name of them. */

typedef struct reading_list {
    fold_match_reading items[FOLD_MATCH_READINGS];
    uint32_t numbers[FOLD_MATCH_READINGS]; /* Among those of fold_all. */
    size_t count;
    bool complete;
} reading_list;

/* Copy a reading with spaces for the marks that part words, without apostrophes and other marks. Returns the letters
 * written, or 0 when the reading kept characters of another script. */
static size_t copy_letters(const fold_result *reading, char *text, uint32_t *source) {
    size_t len = 0;
    for (size_t i = 0; i < reading->text_len; i++) {
        char c = reading->text[i];
        if ((unsigned char)c >= 0x80u) {
            return 0;
        }
        bool parts = c == ' ' || c == '-' || c == '=' || c == '.';
        if (parts || fold_internal_link_symbol(c) != 0) {
            text[len] = parts ? ' ' : c;
            source[len++] = i < reading->src_index_len ? reading->src_index[i] : 0u;
        }
    }
    return len;
}

/* Whether two readings have the same words. */
static bool same_words(const fold_match_reading *a, const fold_match_reading *b) {
    size_t i = 0;
    size_t j = 0;
    for (;;) {
        size_t start_i = i;
        size_t start_j = j;
        while (i < a->len && a->text[i] == ' ') {
            i++;
        }
        while (j < b->len && b->text[j] == ' ') {
            j++;
        }
        if (i == a->len || j == b->len) {
            return i == a->len && j == b->len;
        }
        bool part_i = i > start_i && start_i > 0;
        bool part_j = j > start_j && start_j > 0;
        if (part_i != part_j || a->text[i++] != b->text[j++]) {
            return false;
        }
    }
}

static void add_reading(reading_list *list, const fold_match_reading *reading, uint32_t number) {
    for (size_t i = 0; i < list->count; i++) {
        if (same_words(&list->items[i], reading)) {
            return;
        }
    }
    if (list->count == FOLD_MATCH_READINGS) {
        list->complete = false;
        return;
    }
    list->numbers[list->count] = number;
    list->items[list->count++] = *reading;
}

static fold_status prepare_readings(const fold_links *links, const fold_allocator *alloc, uint32_t language,
                                    const fold_all_result *all, fold_match_name **out) {
    size_t letters = 0;
    for (size_t i = 0; i < all->count; i++) {
        letters += all->items[i].text_len;
    }
    size_t size = letters * (sizeof(uint32_t) + 1u) + sizeof(uint32_t);
    uint32_t *work = fold_internal_alloc(alloc, size, alignof(uint32_t));
    if (work == NULL) {
        return FOLD_NO_MEMORY;
    }
    uint32_t *source = work;
    char *text = (char *)(work + letters);
    reading_list list = {.complete = all->complete};
    for (size_t i = 0; i < all->count; i++) {
        size_t len = copy_letters(&all->items[i], text, source);
        fold_match_reading reading = {.text = text, .len = len, .source = source};
        if (len > 0) {
            add_reading(&list, &reading, (uint32_t)i);
        }
        text += len;
        source += len;
    }
    fold_status st =
        fold_internal_match_prepare(links, alloc, language, list.items, list.numbers, list.count, list.complete, out);
    fold_internal_free(alloc, work, size, alignof(uint32_t));
    return st;
}

fold_status fold_match_prepare_text(const fold_links *links, const fold_tables *tables, const fold_allocator *alloc,
                                    const char *language, size_t language_len, const char *text, size_t text_len,
                                    fold_match_name **out) {
    uint32_t number;
    if (links == NULL || out == NULL || fold_links_language(links, language, language_len, &number) != FOLD_OK) {
        return FOLD_INVALID_ARGUMENT;
    }
    fold_allocator resolved = {0};
    fold_status st = fold_internal_resolve_alloc(alloc, &resolved);
    if (st != FOLD_OK) {
        return st;
    }
    /* A language without conventions of its own keeps the empty set, which reads the primary fold. */
    fold_convention_set conventions = {{0, 0, 0, 0}};
    st = fold_conventions_find(tables, language, language_len, &conventions);
    if (st != FOLD_OK && st != FOLD_INVALID_ARGUMENT) {
        return st;
    }
    fold_all_result all = {0};
    st = fold_all(tables, &resolved, text, text_len, &(fold_options){.conventions = &conventions}, &all);
    if (st == FOLD_OK) {
        st = prepare_readings(links, &resolved, number, &all, out);
        fold_all_free(&resolved, &all);
    }
    return st;
}
