/* Damage a copy of the tables in one or a few places. The loader may reject it. If it accepts it, every text must fold
 * within bounds and come to an end, whatever the readings then are. */
#include "stress.h"

#include "fold_internal.h"

#include <time.h>

enum {
    HEADER = 16,
    ENTRY = 16,
    EXCERPT = 4096,
    MAX_SECONDS = 10,
};

static const unsigned char shipped[] = {
#ifdef FOLD_USE_CORE_TABLES
#include "fold_tables_core.inc"
#else
#include "fold_tables_full.inc"
#endif
};

typedef struct damage {
    unsigned char *blob;
    uint64_t state;
    char text[EXCERPT]; /* Text that reads the damaged records. */
    size_t len;
} damage;

typedef struct section {
    const unsigned char *dir;
    uint32_t offset;
    uint32_t count;
    uint32_t size;
} section;

static uint32_t get(const unsigned char *p) {
    return fold_read_u32(p, 0);
}

static void put(unsigned char *p, uint32_t v) {
    for (size_t i = 0; i < 4; i++) {
        p[i] = (unsigned char)(v >> (8 * i));
    }
}

static uint32_t pick(damage *d, uint32_t below) {
    d->state ^= d->state << 13;
    d->state ^= d->state >> 7;
    d->state ^= d->state << 17;
    return below > 0 ? (uint32_t)((d->state >> 16) % below) : 0;
}

static section section_at(uint32_t index) {
    const unsigned char *dir = shipped + HEADER + (size_t)index * ENTRY;
    return (section){.dir = dir, .offset = get(dir + 4), .count = get(dir + 8), .size = get(dir + 12)};
}

static section section_of(const char *tag) {
    uint32_t i = 0;
    while (memcmp(section_at(i).dir, tag, 4) != 0) {
        i++;
        CHECK(i < get(shipped + 12));
    }
    return section_at(i);
}

static void say(damage *d, const char *text, size_t len) {
    if (len > 0 && d->len + len + 1 < sizeof d->text) {
        memcpy(d->text + d->len, text, len);
        d->len += len;
    }
}

/* Add the letters that a field of an undamaged record stands for, as a string or as a code point. */
static void say_field(damage *d, uint32_t value) {
    section pool = section_of("POOL");
    char encoded[4];
    if (value >= 0x80u && value <= 0x10FFFFu) {
        say(d, encoded, fold_internal_encode_utf8(value, encoded));
    }
    if ((value & 0xFFu) != 0 && (value >> 8) + (value & 0xFFu) <= pool.count) {
        say(d, (const char *)shipped + pool.offset + (value >> 8), value & 0xFFu);
    }
}

static void say_record(damage *d, const section *s, uint32_t row) {
    const unsigned char *p = shipped + s->offset + (size_t)row * s->size;
    bool by_place = memcmp(s->dir, "BMP ", 4) == 0;
    if (by_place) {
        say_field(d, row);
    }
    for (uint32_t f = 0; f + 4 <= s->size && f < 64 && !by_place; f += 4) {
        say_field(d, get(p + f));
    }
}

static uint32_t strange_value(damage *d, uint32_t value, const section *s) {
    section any = section_at(pick(d, get(shipped + 12)));
    switch (pick(d, 14)) {
    case 0:
        return 0;
    case 1:
        return UINT32_MAX;
    case 2:
        return value + 1;
    case 3:
        return value - 1;
    case 4:
        return value ^ (UINT32_C(1) << pick(d, 32));
    case 5:
        return value | 0xFFu; /* The longest string. */
    case 6:
        return (value & ~UINT32_C(0xFF)) | pick(d, 5);
    case 7:
        return s->count > 0 ? s->count - 1 : 0;
    case 8:
        return any.count;
    case 9:
        return any.count > 0 ? get(shipped + any.offset + ((size_t)any.count * any.size / 4 - 1) * 4) : 1;
    case 10:
        return pick(d, 64);
    case 11:
        return pick(d, 0x110000);
    case 12:
        return value / 2;
    default:
        return pick(d, UINT32_MAX);
    }
}

/* A row that is likely to be read: the big sections are mostly picked where the texts of the panel are. */
static uint32_t pick_row(damage *d, const section *s) {
    if (memcmp(s->dir, "BMP ", 4) == 0 && pick(d, 4) != 0) {
        const char *text = stress_panel(pick(d, (uint32_t)stress_panel_count()));
        size_t len = strlen(text);
        uint32_t cp = 0;
        for (size_t pos = 0, stop = pick(d, (uint32_t)len) + 1; pos < stop;) {
            pos += fold_internal_decode_utf8(text, len, pos, &cp);
        }
        return cp < s->count ? cp : 0;
    }
    return pick(d, s->count);
}

static void damage_field(damage *d, const section *s) {
    if (s->count == 0) {
        return;
    }
    uint32_t row = pick_row(d, s);
    say_record(d, s, row);
    unsigned char *p = d->blob + s->offset + (size_t)row * s->size;
    if (s->size < 4) {
        p[pick(d, s->size)] = (unsigned char)pick(d, 256);
        return;
    }
    p += (size_t)pick(d, s->size / 4) * 4;
    put(p, strange_value(d, get(p), s));
}

static void swap_records(damage *d, const section *s) {
    if (s->count < 2) {
        return;
    }
    uint32_t a = pick_row(d, s);
    uint32_t b = pick(d, 2) == 0 ? pick(d, s->count) : (a + 1) % s->count;
    say_record(d, s, a);
    say_record(d, s, b);
    memcpy(d->blob + s->offset + (size_t)a * s->size, shipped + s->offset + (size_t)b * s->size, s->size);
    memcpy(d->blob + s->offset + (size_t)b * s->size, shipped + s->offset + (size_t)a * s->size, s->size);
}

/* Change the letters of a string that a record holds. */
static void damage_string(damage *d, const section *s) {
    section pool = section_of("POOL");
    if (s->count == 0 || s->size < 4 || pool.count == 0) {
        return;
    }
    uint32_t row = pick_row(d, s);
    say_record(d, s, row);
    uint32_t value = get(shipped + s->offset + (size_t)row * s->size + (size_t)pick(d, s->size / 4) * 4);
    uint32_t len = value & 0xFFu;
    if (len == 0 || (value >> 8) + len > pool.count) {
        return;
    }
    if (pick(d, 4) == 0) {
        memset(d->blob + pool.offset + (value >> 8), 0xC3, len);
        return;
    }
    static const char letters[] = "\0 =|.'/:123G9F-^!~aCk\x80\xE3\xFF";
    d->blob[pool.offset + (value >> 8) + pick(d, len)] = (unsigned char)letters[pick(d, sizeof letters - 1)];
}

/* Shorten or move a list of rules, which stays within its section, or change the numbers beside the sections. */
static void damage_list(damage *d) {
    section dir = section_of(pick(d, 3) == 0 ? "META" : "RDIR");
    uint32_t words = dir.count * dir.size / 4;
    uint32_t word = pick(d, words);
    unsigned char *p = d->blob + dir.offset + (size_t)word * 4;
    static const uint32_t few[] = {0, 1, 2, 3, 63};
    uint32_t small = few[pick(d, sizeof few / sizeof few[0])];
    uint32_t value = pick(d, 2) == 0 ? strange_value(d, get(p), &dir) : small;
    put(p, value);
    if (dir.size == 8 && pick(d, 4) == 0) {
        section rules = section_of("RULE");
        uint32_t left = pick(d, 2);
        put(d->blob + dir.offset + (size_t)(word / 2) * 8, rules.count - left);
        put(d->blob + dir.offset + (size_t)(word / 2) * 8 + 4, left);
    }
}

static void damage_directory(damage *d, uint32_t index) {
    unsigned char *entry = d->blob + HEADER + (size_t)index * ENTRY;
    uint32_t field = pick(d, 8) == 0 ? pick(d, 4) : 2;
    section s = section_at(index);
    uint32_t value =
        field == 2 && pick(d, 4) != 0 ? pick(d, s.count + 1) : strange_value(d, get(entry + field * 4), &s);
    put(entry + field * 4, value);
}

static void damage_once(damage *d) {
    uint32_t index = pick(d, get(shipped + 12));
    section s = section_at(index);
    switch (pick(d, 9)) {
    case 8:
        d->blob[pick(d, sizeof shipped)] ^= (unsigned char)(pick(d, 255) + 1);
        return;
    case 0:
        swap_records(d, &s);
        return;
    case 1:
    case 2:
        damage_string(d, &s);
        return;
    case 3:
        damage_directory(d, index);
        return;
    case 4:
        damage_list(d);
        return;
    default:
        damage_field(d, &s);
        return;
    }
}

static void fold_with(const fold_tables *t, const char *text, size_t len) {
    const fold_convention_set every = fold_conventions_all();
    const fold_options options = {.conventions = &every};
    fold_result one = {0};
    fold_all_result all = {0};
    fold_token_list tokens = {0};
    fold_convention convention;
    fold_convention_set found = {0};
    if (fold_all(t, NULL, text, len, &options, &all) == FOLD_OK) {
        fold_all_free(NULL, &all);
    }
    if (fold_normalize_nfc(t, NULL, text, len, &one) == FOLD_OK) {
        fold_result_free(NULL, &one);
    }
    uint32_t kinds = FOLD_TOKENS_INDEX | FOLD_TOKEN_SURFACE | FOLD_TOKEN_SILENT | FOLD_TOKEN_SOUND;
    if (fold_tokens(t, NULL, text, len, kinds, &options, &tokens) == FOLD_OK) {
        fold_tokens_free(NULL, &tokens);
    }
    if (fold_tokens(t, NULL, text, len, kinds, NULL, &tokens) == FOLD_OK) {
        fold_tokens_free(NULL, &tokens);
    }
    for (size_t i = 0; i < fold_convention_count(t); i++) {
        CHECK(fold_convention_at(t, i, &convention) == FOLD_OK);
        (void)fold_conventions_find(t, convention.name, convention.name_len, &found);
    }
    (void)fold_cache_signature(t, &options);
}

/* The view stands at the start of a block that also holds the copy of the tables. */
const fold_tables *stress_load(void) {
    size_t before = fold_tables_storage_size() + 1;
    unsigned char *block = malloc(before + sizeof shipped);
    CHECK(block != NULL);
    memcpy(block + before, shipped, sizeof shipped);
    const fold_tables *t = NULL;
    CHECK(fold_tables_from_memory(block + before, sizeof shipped, block, before - 1, &t) == FOLD_OK);
    CHECK((const void *)t == (const void *)block);
    return t;
}

void stress_unload(const fold_tables *t) {
    free((void *)(uintptr_t)t);
}

static fold_status load(const unsigned char *data, size_t size, void *storage, const fold_tables **out) {
    *out = NULL;
    fold_status st = fold_tables_from_memory(data, size, storage, fold_tables_storage_size(), out);
    CHECK((st == FOLD_OK) == (*out != NULL) && (st == FOLD_OK || st == FOLD_INVALID_TABLES));
    return st;
}

/* Files that end early, and files in which one section is empty. */
void stress_cut_tables(void) {
    void *storage = malloc(fold_tables_storage_size());
    CHECK(storage != NULL);
    const fold_tables *t = NULL;
    uint32_t sections = get(shipped + 12);
    size_t accepted = 0;
    for (uint32_t i = 0; i < sections * 3 + HEADER + 1; i++) {
        size_t size = i;
        if (i > HEADER) {
            section s = section_at((i - HEADER - 1) / 3);
            size_t ends[] = {s.offset, s.offset + (size_t)s.count * s.size / 2, s.offset + (size_t)s.count * s.size};
            size = ends[(i - HEADER - 1) % 3];
        }
        if (size == sizeof shipped) {
            continue;
        }
        unsigned char *part = malloc(size + 1);
        CHECK(part != NULL);
        memcpy(part + 1, shipped, size);
        CHECK(load(part + 1, size, storage, &t) == FOLD_INVALID_TABLES);
        free(part);
    }
    unsigned char *blob = malloc(sizeof shipped);
    CHECK(blob != NULL);
    memcpy(blob, shipped, sizeof shipped);
    for (uint32_t i = 0; i < sections; i++) {
        section s = section_at(i);
        size_t at = HEADER + (size_t)i * ENTRY;
        put(blob + at + 8, 0);
        put(blob + at + 4, (uint32_t)sizeof shipped);
        if (load(blob, sizeof shipped, storage, &t) == FOLD_OK) {
            accepted++;
            for (size_t k = 0; k < stress_panel_count(); k++) {
                fold_with(t, stress_panel(k), strlen(stress_panel(k)));
            }
        }
        put(blob + at + 8, s.count);
        put(blob + at + 4, s.offset);
    }
    CHECK(load(blob, sizeof shipped, storage, &t) == FOLD_OK);
    free(blob);
    free(storage);
    printf("stress: %u sections cut or emptied, %zu still accepted\n", (unsigned)sections, accepted);
}

/* Returns whether the loader accepted the damaged copy. */
static bool try_one(uint64_t seed, unsigned char *blob, void *storage) {
    damage d = {.blob = blob, .state = seed * UINT64_C(0x9E3779B97F4A7C15) + 1};
    memcpy(blob, shipped, sizeof shipped);
    for (uint32_t n = pick(&d, 3) + 1; n > 0; n--) {
        damage_once(&d);
    }
    const fold_tables *t = NULL;
    if (load(blob, sizeof shipped, storage, &t) != FOLD_OK) {
        return false;
    }
    clock_t start = clock();
    fold_with(t, d.text, d.len);
    d.len = 0;
    for (size_t i = 0; i < 24; i++) {
        size_t len = 0;
        const char *text = stress_corpus(pick(&d, UINT32_MAX), &len);
        say(&d, text, len);
        say(&d, " ", 1);
    }
    fold_with(t, d.text, d.len);
    double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
    char number[32];
    (void)snprintf(number, sizeof number, "seed %llu", (unsigned long long)seed);
    CHECK_MSG(seconds < (double)MAX_SECONDS, number);
    return true;
}

void stress_tables(uint64_t seed, size_t count, bool verbose) {
    unsigned char *blob = malloc(sizeof shipped);
    void *storage = malloc(fold_tables_storage_size());
    CHECK(blob != NULL && storage != NULL);
    size_t accepted = 0;
    for (size_t i = 0; i < count; i++) {
        if (verbose) {
            fprintf(stderr, "seed %llu\n", (unsigned long long)(seed + i));
        }
        accepted += try_one(seed + i, blob, storage) ? 1u : 0u;
    }
    free(storage);
    free(blob);
    printf("stress: %zu damaged tables, %zu accepted\n", count, accepted);
}
