#include "fold_links.h"

/* Turn the readings of a text into the letters that links know, and make a name of them. */

typedef struct reading_list {
    fold_match_reading items[FOLD_MATCH_READINGS];
    uint32_t numbers[FOLD_MATCH_READINGS]; /* Among those of fold_all. */
    size_t count;
    bool complete;
} reading_list;

/* Room for the readings and for the places of the original. */
typedef struct letter_builder {
    char *text;
    uint32_t *source;
    uint32_t *source_end;
    unsigned char *places; /* PLACE_* for each scalar of the original. */
    size_t place_count;
} letter_builder;

enum { PLACE_SILENT, PLACE_BETWEEN, PLACE_SPELLED };

/* Whether a character of a reading parts two words. Apostrophes, quotes and the like join what is on their sides. */
static bool parts_words(char c) {
    static const char parts[] = "-=.,;:/\\|&+()[]{}<>_";
    return (unsigned char)c <= ' ' || memchr(parts, c, sizeof parts - 1) != NULL;
}

/* Give each letter the places around it that no letter was read from, up to the edges of the word. */
static void find_ends(const letter_builder *b, size_t len) {
    for (size_t i = 0; i < b->place_count; i++) {
        b->places[i] = b->places[i] == PLACE_BETWEEN ? PLACE_BETWEEN : PLACE_SILENT;
    }
    for (size_t i = 0; i < len; i++) {
        if (b->text[i] != ' ') {
            b->places[b->source[i]] = PLACE_SPELLED;
        }
    }
    for (size_t i = 0; i < len; i++) {
        uint32_t begin = b->source[i];
        uint32_t end = begin + 1u;
        while (end < b->place_count && b->places[end] == PLACE_SILENT) {
            end++;
        }
        while (begin > 0 && b->places[begin - 1u] == PLACE_SILENT) {
            begin--;
        }
        b->source_end[i] = end;
        /* Silent places after another letter are already its own. */
        if (begin == 0 || b->places[begin - 1u] == PLACE_BETWEEN) {
            b->source[i] = begin;
        }
    }
}

/* Copy a reading with spaces for the marks that part words and without the other marks. Returns the letters written, or
 * 0 when the reading kept characters of another script. */
static size_t copy_letters(const fold_result *reading, const letter_builder *b) {
    size_t len = 0;
    for (size_t i = 0; i < reading->text_len; i++) {
        char c = reading->text[i];
        if ((unsigned char)c >= 0x80u) {
            return 0;
        }
        bool parts = parts_words(c);
        if (parts || fold_internal_link_symbol(c) != 0) {
            b->text[len] = parts ? ' ' : c;
            b->source[len++] = i < reading->src_index_len ? reading->src_index[i] : 0u;
        }
    }
    find_ends(b, len);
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

static fold_status prepare_readings(const fold_links *links, const fold_tables *tables, const fold_allocator *alloc,
                                    uint32_t language, const char *src, size_t src_len, const fold_all_result *all,
                                    fold_match_name **out) {
    size_t letters = 0;
    for (size_t i = 0; i < all->count; i++) {
        letters += all->items[i].text_len;
    }
    if (src_len > SIZE_MAX / 2 || letters > (SIZE_MAX / 2 - sizeof(uint32_t)) / (2 * sizeof(uint32_t) + 1u)) {
        return FOLD_OVERFLOW;
    }
    size_t size = letters * (2 * sizeof(uint32_t) + 1u) + src_len + sizeof(uint32_t);
    uint32_t *work = fold_internal_alloc(alloc, size, alignof(uint32_t));
    if (work == NULL) {
        return FOLD_NO_MEMORY;
    }
    letter_builder b = {.source = work, .source_end = work + letters, .text = (char *)(work + 2 * letters)};
    b.places = (unsigned char *)b.text + letters;
    for (size_t at = 0; at < src_len;) {
        uint32_t cp = 0;
        at += fold_internal_decode_utf8(src, src_len, at, &cp);
        bool between = fold_internal_is_separator(cp) || fold_internal_is_break(tables, cp);
        b.places[b.place_count++] = between ? PLACE_BETWEEN : PLACE_SILENT;
    }
    reading_list list = {.complete = all->complete};
    for (size_t i = 0; i < all->count; i++) {
        size_t len = copy_letters(&all->items[i], &b);
        fold_match_reading reading = {.text = b.text, .len = len, .source = b.source, .source_end = b.source_end};
        if (len > 0) {
            add_reading(&list, &reading, (uint32_t)i);
        }
        b.text += len;
        b.source += len;
        b.source_end += len;
    }
    fold_status st =
        fold_internal_match_prepare(links, alloc, language, list.items, list.numbers, list.count, list.complete, out);
    fold_internal_free(alloc, work, size, alignof(uint32_t));
    return st;
}

/* The number of a language, or that of und when the links have it and lack the language. A tag such as zh-Hant is
 * refused rather than compared worse than zh. */
static fold_status find_language(const fold_links *links, const char *code, size_t len, uint32_t *number) {
    fold_status st = fold_links_language(links, code, len, number);
    if (st == FOLD_OK || code == NULL || len < 2 || len > 3) {
        return st;
    }
    for (size_t i = 0; i < len; i++) {
        if (code[i] < 'a' || code[i] > 'z') {
            return st;
        }
    }
    return fold_links_language(links, "und", 3, number);
}

fold_status fold_match_prepare_text(const fold_links *links, const fold_tables *tables, const fold_allocator *alloc,
                                    const char *language, size_t language_len, const char *text, size_t text_len,
                                    fold_match_name **out) {
    uint32_t number;
    if (links == NULL || out == NULL || find_language(links, language, language_len, &number) != FOLD_OK) {
        return FOLD_INVALID_ARGUMENT;
    }
    fold_allocator resolved = {0};
    fold_status st = fold_internal_resolve_alloc(alloc, &resolved);
    st = st == FOLD_OK ? fold_internal_resolve_tables(tables, &tables) : st;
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
        st = prepare_readings(links, tables, &resolved, number, text, text_len, &all, out);
        fold_all_free(&resolved, &all);
    }
    return st;
}
