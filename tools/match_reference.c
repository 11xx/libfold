/* Turn the learned weights of a reference into links files, then compare every cost and every score with it.
 * Usage: match_reference REFERENCE OUTPUT, after running the reference's own check. With a third argument, tables, the
 * folder has weights without stored scores: only the costs are compared, and the files get cutoffs of zero. */
#include "fold_links.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum {
    MAX_LANGUAGES = 32,
    MAX_PATH = 1024,
    K = FOLD_LINK_CLASSES,
    TOLERANCE = 1, /* How far a stored penalty may sit from the exact one, in its last place. */
    VOTE_SHIFT = 6, /* Extra fraction bits while looking for the shared part. */
    ROUNDS = 1000,
    KINDS = 2,
    READING_CHARGE = 22, /* For each doubling of the readings, in FOLD_MATCH_UNIT parts. */
};

typedef struct buffer {
    unsigned char *data;
    size_t size;
} buffer;

typedef struct row {
    uint32_t language;
    uint32_t code;
    uint32_t spelling;
    int64_t exact[K]; /* Penalties with VOTE_SHIFT more bits. */
    uint32_t value[K];
} row;

/* Everything the links file holds, before it is packed. */
typedef struct model {
    const char *profile;
    bool tables_only;
    char names[MAX_LANGUAGES][5];
    uint32_t first[MAX_LANGUAGES + 1];
    uint32_t languages;
    row *rows;
    uint32_t row_count;
    uint16_t codes[FOLD_LINK_CODES];
    uint32_t spellings;
    uint32_t general[FOLD_LINK_CODES][K];
    uint32_t scales[MAX_LANGUAGES][K];
    int32_t *background;
    int32_t *costs[MAX_LANGUAGES][MAX_LANGUAGES];
} model;

static void fail(const char *what, const char *detail) {
    fprintf(stderr, "FAIL: %s: %s\n", what, detail);
    exit(1);
}

static void *get(size_t count, size_t size) {
    void *p = calloc(count == 0 ? 1 : count, size);
    if (p == NULL) {
        fail("no memory", "calloc");
    }
    return p;
}

static buffer read_file(const char *root, const char *name) {
    char path[MAX_PATH];
    if (snprintf(path, sizeof path, "%s/%s", root, name) >= (int)sizeof path) {
        fail("path too long", name);
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL || fseek(f, 0, SEEK_END) != 0) {
        fail("cannot read, run the reference's check.sh first", path);
    }
    long size = ftell(f);
    rewind(f);
    buffer b = {.data = get((size_t)size + 1, 1), .size = (size_t)size};
    if (fread(b.data, 1, b.size, f) != b.size) {
        fail("cannot read", path);
    }
    fclose(f);
    return b;
}

/* The profile or set stands between the two parts of the name. */
static buffer read_profile_file(const char *root, const char *before, const char *profile, const char *after) {
    char name[MAX_PATH];
    snprintf(name, sizeof name, "%s%s%s", before, profile, after);
    return read_file(root, name);
}

/* 2^32 * log2(x) for x in [1, 2) with 31 fraction bits: one squaring for each bit of the answer. */
static uint32_t log2_fraction(uint32_t x) {
    uint32_t result = 0;
    for (int bit = 31; bit >= 0; bit--) {
        uint64_t square = (uint64_t)x * x;
        bool two = square >> 63 != 0;
        x = (uint32_t)(square >> (two ? 32 : 31));
        result |= two ? UINT32_C(1) << bit : 0u;
    }
    return result;
}

/* -2^32 * log2 of a positive float below one. Working from its bits gives every machine the same tables. */
static int64_t penalty_of(const unsigned char *raw) {
    uint32_t bits = fold_read_u32(raw, 0);
    uint32_t exponent = bits >> 23;
    if (exponent == 0 || exponent >= 127) {
        fail("a weight is out of range", "fit");
    }
    return (int64_t)(127 - exponent) * (INT64_C(1) << 32) - log2_fraction(((bits & 0x7FFFFFu) | 0x800000u) << 8);
}

/* The class weight is split evenly between the two sides, so that a link costs the sum of two penalties. */
static int64_t exact_penalty(const unsigned char *weight, const unsigned char *class_weight) {
    int64_t doubled = 2 * penalty_of(weight) + penalty_of(class_weight);
    return (doubled * 5814540) >> 31; /* ln 2 with 23 fraction bits, and 16 << (FOLD_LINK_SHIFT + VOTE_SHIFT). */
}
static_assert((int)FOLD_LINK_SHIFT + (int)VOTE_SHIFT == 21, "exact_penalty has the shift written out");

static uint32_t code_of(const char *text, size_t len) {
    uint32_t first = len > 0 ? fold_internal_link_symbol(text[0]) : 0u;
    uint32_t second = len > 1 ? fold_internal_link_symbol(text[1]) : 0u;
    if (len > 2 || (len > 0 && first == 0) || (len > 1 && second == 0)) {
        fail("a spelling is not one or two letters", "vocab.R");
    }
    return fold_internal_link_code(first, second);
}

/* Each language's spellings in the order of the reference, after the empty one. */
static void read_vocabulary(model *m, const char *root) {
    buffer file = read_file(root, "dev/vocab.R");
    size_t lines = 0;
    for (size_t i = 0; i < file.size; i++) {
        lines += file.data[i] == '\n';
    }
    m->rows = get(lines + MAX_LANGUAGES, sizeof *m->rows);
    bool seen[FOLD_LINK_CODES] = {false};
    for (char *line = (char *)file.data; *line != '\0'; line = strchr(line, '\n') + 1) {
        size_t code_len = strcspn(line, "\t");
        const char *text = line + code_len + 1;
        const char *last = m->languages > 0 ? m->names[m->languages - 1] : "";
        if (strlen(last) != code_len || memcmp(last, line, code_len) != 0) {
            if (m->languages == MAX_LANGUAGES || code_len > 4) {
                fail("too many languages or a long code", "vocab.R");
            }
            memcpy(m->names[m->languages], line, code_len);
            m->first[m->languages] = m->row_count;
            m->rows[m->row_count++].language = m->languages++;
        }
        row *r = &m->rows[m->row_count++];
        r->language = m->languages - 1;
        r->code = code_of(text, strcspn(text, "\t"));
        seen[r->code] = true;
    }
    m->first[m->languages] = m->row_count;
    seen[0] = true;
    uint32_t numbers[FOLD_LINK_CODES] = {0};
    for (uint32_t code = 0; code < FOLD_LINK_CODES; code++) {
        if (seen[code]) {
            numbers[code] = m->spellings;
            m->codes[m->spellings++] = (uint16_t)code;
        }
    }
    for (uint32_t i = 0; i < m->row_count; i++) {
        m->rows[i].spelling = numbers[m->rows[i].code];
        if (i > m->first[m->rows[i].language] && m->rows[i].code <= m->rows[i - 1].code) {
            fail("spellings out of order", "vocab.R");
        }
    }
    free(file.data);
}

static void read_weights(model *m, const char *root) {
    buffer fit = read_profile_file(root, "dev/fit.", m->profile, "");
    if (fit.size != ((size_t)m->row_count + 1) * K * 4) {
        fail("wrong size", "fit");
    }
    const unsigned char *class_weights = fit.data + (size_t)m->row_count * K * 4;
    for (size_t i = 0; i < m->row_count; i++) {
        for (size_t k = 0; k < K; k++) {
            m->rows[i].exact[k] = exact_penalty(fit.data + (i * K + k) * 4, class_weights + k * 4);
        }
    }
    free(fit.data);

    buffer background = read_profile_file(root, "dev/", m->profile, ".background");
    buffer costs = read_profile_file(root, "dev/", m->profile, ".costs");
    if (background.size != (size_t)m->row_count * 4) {
        fail("wrong size", "background");
    }
    m->background = get(m->row_count, sizeof *m->background);
    for (size_t i = 0; i < m->row_count; i++) {
        m->background[i] = (int32_t)fold_read_u32(background.data, i * 4);
    }
    size_t at = 0;
    for (uint32_t a = 0; a < m->languages; a++) {
        for (uint32_t b = a; b < m->languages; b++) {
            size_t cells = (size_t)(m->first[a + 1] - m->first[a]) * (m->first[b + 1] - m->first[b]);
            m->costs[a][b] = get(cells, sizeof(int32_t));
            if (cells * 4 > costs.size - at) {
                fail("wrong size", "costs");
            }
            memcpy(m->costs[a][b], costs.data + at, cells * 4);
            at += cells * 4;
        }
    }
    if (at != costs.size) {
        fail("wrong size", "costs");
    }
    free(background.data);
    free(costs.data);
}

static int compare_i64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a;
    int64_t y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}

typedef int64_t language_values[MAX_LANGUAGES];

typedef struct vote {
    size_t count;
    int64_t value;
} vote;

/* The value that most of the numbers share, within one place of a stored penalty. */
static vote most_common(int64_t *values, size_t count) {
    vote best = {0};
    qsort(values, count, sizeof *values, compare_i64);
    for (size_t end = 0, start = 0; end < count; end++) {
        while (values[end] - values[start] > INT64_C(1) << VOTE_SHIFT) {
            start++;
        }
        if (end - start + 1 > best.count) {
            best = (vote){end - start + 1, (values[start] + values[end]) / 2};
        }
    }
    return best;
}

/* How far apart two languages sit in one class, going by the spellings they have in common. */
static vote distance(const model *m, uint32_t a, uint32_t b, size_t k) {
    int64_t values[FOLD_LINK_CODES];
    size_t count = 0;
    for (uint32_t i = m->first[a], j = m->first[b]; i < m->first[a + 1] && j < m->first[b + 1];) {
        const row *x = &m->rows[i];
        const row *y = &m->rows[j];
        if (x->code == y->code) {
            values[count++] = y->exact[k] - x->exact[k];
        }
        i += x->code <= y->code;
        j += y->code <= x->code;
    }
    return most_common(values, count);
}

/* Place every language in one class, starting from the first and always adding the one with most votes. */
static void place_languages(const model *m, size_t k, int64_t places[MAX_LANGUAGES]) {
    vote votes[MAX_LANGUAGES];
    bool placed[MAX_LANGUAGES] = {true};
    places[0] = 0;
    for (uint32_t a = 1; a < m->languages; a++) {
        votes[a] = distance(m, 0, a, k);
    }
    for (uint32_t step = 1; step < m->languages; step++) {
        uint32_t next = 0;
        for (uint32_t a = 1; a < m->languages; a++) {
            next = !placed[a] && (next == 0 || votes[a].count > votes[next].count) ? a : next;
        }
        placed[next] = true;
        places[next] = votes[next].value;
        for (uint32_t a = 1; a < m->languages; a++) {
            vote v = placed[a] ? (vote){0} : distance(m, next, a, k);
            if (v.count > votes[a].count) {
                votes[a] = (vote){v.count, v.value + places[next]};
            }
        }
    }
    int64_t low = places[0];
    for (uint32_t a = 1; a < m->languages; a++) {
        low = places[a] < low ? places[a] : low;
    }
    for (uint32_t a = 0; a < m->languages; a++) {
        places[a] -= low;
    }
}

static uint32_t rounded(int64_t exact, uint32_t top) {
    int64_t value = (exact + (INT64_C(1) << (VOTE_SHIFT - 1))) >> VOTE_SHIFT;
    if (value < 0) {
        return 0;
    }
    if (value > (int64_t)top) {
        return top;
    }
    return (uint32_t)value;
}

static uint32_t shared_value(const model *m, const row *r, size_t k) {
    uint32_t value = m->general[r->spelling][k] + m->scales[r->language][k];
    return value < FOLD_LINK_CAP ? value : FOLD_LINK_CAP;
}

/* Split the penalties into a part all languages share and what is left to each. */
static void find_shared(model *m) {
    language_values *votes = get(m->spellings, sizeof *votes);
    for (size_t k = 0; k < K; k++) {
        int64_t places[MAX_LANGUAGES];
        size_t counts[FOLD_LINK_CODES] = {0};
        place_languages(m, k, places);
        for (uint32_t i = 0; i < m->row_count; i++) {
            const row *r = &m->rows[i];
            votes[r->spelling][counts[r->spelling]++] = r->exact[k] - places[r->language];
        }
        for (uint32_t a = 0; a < m->languages; a++) {
            m->scales[a][k] = rounded(places[a], FOLD_LINK_CAP);
        }
        for (uint32_t s = 0; s < m->spellings; s++) {
            m->general[s][k] = rounded(most_common(votes[s], counts[s]).value, 0xFFFFFFu);
        }
        for (uint32_t i = 0; i < m->row_count; i++) {
            row *r = &m->rows[i];
            uint32_t exact = rounded(r->exact[k], FOLD_LINK_CAP);
            uint32_t shared = shared_value(m, r, k);
            r->value[k] = (shared > exact ? shared - exact : exact - shared) <= TOLERANCE ? shared : exact;
        }
    }
    free(votes);
}

/* What the reference's float arithmetic gave for two rows. */
static int32_t wanted_cost(const model *m, uint32_t i, uint32_t j) {
    uint32_t a = m->rows[i].language;
    uint32_t b = m->rows[j].language;
    if (a > b) {
        return wanted_cost(m, j, i);
    }
    size_t width = m->first[b + 1] - m->first[b];
    return m->costs[a][b][(i - m->first[a]) * width + (j - m->first[b])];
}

/* Whether the reference gives two spellings of one language another cost in the other order. Its products round
 * differently, and no table of sums can follow. */
static bool depends_on_order(const model *m, uint32_t i, uint32_t j) {
    return m->rows[i].language == m->rows[j].language && wanted_cost(m, i, j) != wanted_cost(m, j, i);
}

static bool both_empty(const model *m, uint32_t i, uint32_t j) {
    return m->rows[i].code == 0 && m->rows[j].code == 0;
}

typedef uint32_t link_row[FOLD_LINK_LANES];

typedef struct repair {
    link_row *lanes;
    bool *moved;
    uint32_t random;
} repair;

/* Lower or raise the sum of two penalties by moving one of them. */
static void move_one(repair *fix, uint32_t i, uint32_t j, size_t k, int64_t by) {
    fix->random = fix->random * 1664525u + 1013904223u;
    uint32_t r = fix->random >> 31 != 0 ? i : j;
    int64_t value = (int64_t)fix->lanes[r][k] + by;
    fix->lanes[r][k] = value < 0 ? 0u : (uint32_t)value;
    fix->moved[r] = true;
}

/* Give two rows the wanted cost with the least change. Returns whether anything had to move. */
static bool repair_cost(const model *m, repair *fix, uint32_t i, uint32_t j) {
    const uint32_t *a = fix->lanes[i];
    const uint32_t *b = fix->lanes[j];
    int32_t wanted = -wanted_cost(m, i, j);
    int32_t cost = (int32_t)fold_internal_link_cost(a, b);
    if (cost == wanted || both_empty(m, i, j) || depends_on_order(m, i, j)) {
        return false;
    }
    const int64_t half = INT64_C(1) << (FOLD_LINK_SHIFT - 1);
    int64_t low = ((int64_t)wanted << FOLD_LINK_SHIFT) - half;
    int64_t high = low + 2 * half - 1;
    size_t best = 0;
    for (size_t k = 0; k < K; k++) {
        best = a[k] + b[k] < a[best] + b[best] ? k : best;
        if (cost < wanted && (int64_t)a[k] + b[k] < low) {
            move_one(fix, i, j, k, low - ((int64_t)a[k] + b[k]));
        }
    }
    if (cost > wanted) {
        move_one(fix, i, j, best, high - ((int64_t)a[best] + b[best]));
    }
    return true;
}

/* Move single penalties by a hair until every cost is the wanted one. */
static void repair_costs(model *m) {
    repair fix = {
        .lanes = get(m->row_count, sizeof *fix.lanes),
        .moved = get(m->row_count, sizeof *fix.moved),
        .random = 1,
    };
    bool *check = get(m->row_count, sizeof *check);
    for (uint32_t i = 0; i < m->row_count; i++) {
        check[i] = true;
        for (size_t k = 0; k < FOLD_LINK_LANES; k++) {
            fix.lanes[i][k] = k < K ? m->rows[i].value[k] : (uint32_t)FOLD_LINK_CAP;
        }
    }
    size_t repairs = 0;
    size_t left = 1;
    int round = 0;
    for (; left > 0 && round < ROUNDS; round++) {
        left = 0;
        for (uint32_t i = 0; i < m->row_count; i++) {
            for (uint32_t j = check[i] ? 0 : i; j < m->row_count; j++) {
                if (check[i] ? !check[j] || j >= i : check[j]) {
                    left += repair_cost(m, &fix, i, j);
                }
            }
        }
        repairs += left;
        memcpy(check, fix.moved, m->row_count * sizeof *check);
        memset(fix.moved, 0, m->row_count * sizeof *fix.moved);
    }
    if (left > 0) {
        fail("no table of penalties gives these costs", m->profile);
    }
    printf("%s: %zu repairs in %d rounds\n", m->profile, repairs, round);
    for (uint32_t i = 0; i < m->row_count; i++) {
        memcpy(m->rows[i].value, fix.lanes[i], sizeof m->rows[i].value);
    }
    free(fix.lanes);
    free(fix.moved);
    free(check);
}

static void put(buffer *out, uint32_t value, size_t bytes) {
    for (size_t i = 0; i < bytes; i++) {
        out->data[out->size++] = (unsigned char)(value >> (8 * i));
    }
}

static void put_languages(const model *m, buffer *out, const uint32_t *masks) {
    uint32_t own = 0;
    for (uint32_t a = 0; a < m->languages; a++) {
        for (size_t i = 0; i < 4; i++) {
            put(out, (unsigned char)m->names[a][i], 1);
        }
        put(out, m->first[a], 4);
        put(out, own, 4);
        for (uint32_t i = m->first[a]; i < m->first[a + 1]; i++) {
            for (size_t k = 0; k < K; k++) {
                own += masks[i] >> k & 1u;
            }
        }
    }
    for (uint32_t s = 0; s < m->spellings; s++) {
        put(out, m->codes[s], 2);
    }
    size_t bitmap = (m->spellings + 7u) / 8u;
    for (uint32_t i = 0; i < m->row_count; i++) {
        size_t bit = m->rows[i].language * bitmap * 8 + m->rows[i].spelling;
        out->data[out->size + bit / 8] |= (unsigned char)(1u << (bit % 8));
    }
    out->size += m->languages * bitmap;
}

/* From tools/matchbench/cutoffs.py: the score to exceed for review and for a match. */
static void put_cutoffs(const model *m, buffer *out) {
    static const struct {
        const char *profile;
        const char name[8];
        uint32_t review;
        uint32_t match;
    } cutoffs[] = {
        {"full", "people", 256, 488},
        {"full", "places", 258, 510},
        {"small", "people", 264, 516},
        {"small", "places", 266, 517},
    };
    for (size_t i = 0; i < sizeof cutoffs / sizeof *cutoffs; i++) {
        if (strcmp(cutoffs[i].profile, m->profile) == 0) {
            for (size_t j = 0; j < sizeof cutoffs[i].name; j++) {
                put(out, (unsigned char)cutoffs[i].name[j], 1);
            }
            put(out, m->tables_only ? 0u : cutoffs[i].review, 4);
            put(out, m->tables_only ? 0u : cutoffs[i].match, 4);
        }
    }
}

/* The links file, laid out as data/LINKS.md says. */
static buffer pack(const model *m) {
    buffer out = {.data = get(4u << 20, 1)};
    uint32_t *masks = get(m->row_count, sizeof *masks);
    uint32_t owns = 0;
    for (uint32_t i = 0; i < m->row_count; i++) {
        for (size_t k = 0; k < K; k++) {
            if (m->rows[i].value[k] != shared_value(m, &m->rows[i], k)) {
                masks[i] |= 1u << k;
                owns++;
            }
        }
    }
    const uint32_t header[] = {
        0,
        FOLD_LINKS_VERSION,
        0,
        m->languages,
        m->spellings,
        m->row_count,
        owns,
        (uint32_t)FOLD_LINK_CLASSES | (uint32_t)FOLD_LINK_SHIFT << 8,
        KINDS,
        READING_CHARGE,
    };
    for (size_t i = 0; i < sizeof header / sizeof *header; i++) {
        put(&out, header[i], 4);
    }
    memcpy(out.data, "MZFK", 4);
    put_languages(m, &out, masks);
    for (size_t i = 0; i < m->languages * (size_t)K; i++) {
        put(&out, m->scales[i / K][i % K], 4);
    }
    for (size_t i = 0; i < m->spellings * (size_t)K; i++) {
        put(&out, m->general[i / K][i % K], 3);
    }
    for (uint32_t i = 0; i < m->row_count; i++) {
        put(&out, masks[i], 4);
    }
    uint32_t start = 0;
    for (uint32_t i = 0; i < m->row_count; i++) {
        start = i == m->first[m->rows[i].language] ? 0u : start;
        put(&out, start, 2);
        for (size_t k = 0; k < K; k++) {
            start += masks[i] >> k & 1u;
        }
    }
    for (uint32_t i = 0; i < m->row_count; i++) {
        put(&out, (uint32_t)-m->background[i], 1);
    }
    for (size_t i = 0; i < m->row_count * (size_t)K; i++) {
        if ((masks[i / K] >> (i % K) & 1u) != 0) {
            put(&out, m->rows[i / K].value[i % K], 3);
        }
    }
    put_cutoffs(m, &out);
    uint32_t digest = fold_internal_links_digest(out.data + 12, out.size - 12);
    memcpy(out.data + 8,
           (unsigned char[]){(unsigned char)digest, (unsigned char)(digest >> 8), (unsigned char)(digest >> 16),
                             (unsigned char)(digest >> 24)},
           4);
    printf("%s: %zu bytes, %u of %zu penalties belong to one language\n", m->profile, out.size, owns,
           m->row_count * (size_t)K);
    free(masks);
    return out;
}

/* Read every row back through the library and compare every cost and background with the reference. */
static void check_costs(const model *m, const fold_links *links) {
    link_row *lanes = get(m->row_count, sizeof *lanes);
    for (uint32_t i = 0; i < m->row_count; i++) {
        const row *r = &m->rows[i];
        uint32_t number = fold_internal_links_row(links, r->language, r->code);
        if (number != i ||
            fold_internal_links_expand(links, r->language, number, r->code, lanes[i]) != (uint32_t)-m->background[i]) {
            fail("a spelling or its background differs", m->profile);
        }
    }
    size_t cells = 0;
    size_t wrong = 0;
    size_t skipped = 0;
    for (uint32_t i = 0; i < m->row_count; i++) {
        for (uint32_t j = m->first[m->rows[i].language]; j < m->row_count; j++) {
            if (both_empty(m, i, j)) {
                continue;
            }
            cells++;
            if (-(int32_t)fold_internal_link_cost(lanes[i], lanes[j]) != wanted_cost(m, i, j)) {
                skipped += depends_on_order(m, i, j);
                wrong += !depends_on_order(m, i, j);
            }
        }
    }
    printf("%s: %zu costs compared, %zu differ, %zu more depend on the order within one language\n", m->profile, cells,
           wrong, skipped);
    if (wrong > 0) {
        fail("costs differ", m->profile);
    }
    free(lanes);
}

typedef struct names {
    fold_match_name **items;
    size_t count;
} names;

/* One name a line: item, part, language, and its readings between bars. */
static names read_names(const fold_links *links, const char *root, const char *set) {
    buffer file = read_profile_file(root, "", set, "/strings.R");
    names out = {0};
    for (size_t i = 0; i < file.size; i++) {
        out.count += file.data[i] == '\n';
    }
    out.items = get(out.count, sizeof(fold_match_name *));
    char *line = (char *)file.data;
    for (size_t n = 0; n < out.count; n++) {
        char *end = strchr(line, '\n');
        const char *language = strchr(strchr(line, '\t') + 1, '\t') + 1;
        size_t language_len = strcspn(language, "\t");
        fold_match_reading readings[2 * FOLD_MATCH_READINGS];
        size_t count = 0;
        for (const char *at = language + language_len + 1; at < end;) {
            size_t len = strcspn(at, "|\n");
            if (count == sizeof readings / sizeof *readings) {
                fail("too many readings", set);
            }
            readings[count++] = (fold_match_reading){.text = at, .len = len};
            at += len + 1;
        }
        uint32_t number;
        if (fold_links_language(links, language, language_len, &number) != FOLD_OK ||
            fold_match_prepare(links, NULL, number, readings, count, &out.items[n]) != FOLD_OK) {
            fail("a name could not be prepared", set);
        }
        line = end + 1;
    }
    free(file.data);
    return out;
}

/* The reference has no charge for several readings, divides by the unit and marks a name without readings with -1e9. */
static float as_reference(const fold_match *match, const fold_match_name *a, const fold_match_name *b) {
    int32_t charge = fold_internal_match_charge(a) + fold_internal_match_charge(b);
    return match->comparable ? (float)(match->score + charge) / (float)FOLD_MATCH_UNIT : -1e9f;
}

static size_t check_pairs(const char *root, const names *all, const char *set, const char *kind, const char *profile) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/pairs.%s", set, kind);
    buffer pairs = read_file(root, path);
    snprintf(path, sizeof path, "expected/%s/out.%s.%s", set, profile, kind);
    buffer expected = read_file(root, path);
    size_t count = pairs.size / 8;
    if (count == 0 || expected.size != count * 4) {
        fail("pairs and scores differ in number", path);
    }
    size_t wrong = 0;
    clock_t start = clock();
    for (size_t i = 0; i < count; i++) {
        uint32_t a = fold_read_u32(pairs.data, i * 8);
        uint32_t b = fold_read_u32(pairs.data, i * 8 + 4);
        fold_match match;
        if (a >= all->count || b >= all->count ||
            fold_match_compare(NULL, all->items[a], all->items[b], &match) != FOLD_OK) {
            fail("a pair could not be compared", path);
        }
        float score = as_reference(&match, all->items[a], all->items[b]);
        if (memcmp(&score, expected.data + i * 4, sizeof score) != 0) {
            float other;
            memcpy(&other, expected.data + i * 4, sizeof other);
            if (wrong++ < 5) {
                printf("  pair %zu, names %u and %u: %.5f, expected %.5f\n", i, a, b, (double)score, (double)other);
            }
        }
    }
    double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
    printf("%s: %zu scores compared, %zu differ, %.1f us a pair\n", path, count, wrong, 1e6 * seconds / (double)count);
    free(pairs.data);
    free(expected.data);
    return wrong;
}

static size_t check_scores(const char *root, const fold_links *links, const char *profile) {
    static const char *const kinds[2][5] = {{"peoplecal", "peopletest", "citiescal", "citiestest"},
                                            {"peopletest", "citiestest"}};
    static const char *const sets[2] = {"dev", "sealed"};
    size_t wrong = 0;
    for (size_t s = 0; s < 2; s++) {
        names all = read_names(links, root, sets[s]);
        for (size_t k = 0; kinds[s][k] != NULL; k++) {
            wrong += check_pairs(root, &all, sets[s], kinds[s][k], profile);
        }
        for (size_t i = 0; i < all.count; i++) {
            fold_match_free(NULL, all.items[i]);
        }
        free(all.items);
    }
    return wrong;
}

int main(int argc, char **argv) {
    static const char *const profiles[] = {"full", "small"};
    bool tables_only = argc == 4 && strcmp(argv[3], "tables") == 0;
    if (argc != 3 && !tables_only) {
        fprintf(stderr, "usage: %s REFERENCE OUTPUT [tables]\n", argv[0]);
        return 2;
    }
    size_t wrong = 0;
    for (size_t p = 0; p < 2; p++) {
        model *m = get(1, sizeof *m);
        m->profile = profiles[p];
        m->tables_only = tables_only;
        read_vocabulary(m, argv[1]);
        read_weights(m, argv[1]);
        find_shared(m);
        repair_costs(m);
        buffer file = pack(m);
        char path[MAX_PATH];
        snprintf(path, sizeof path, "%s/links.%s", argv[2], profiles[p]);
        FILE *f = fopen(path, "wb");
        if (f == NULL || fwrite(file.data, 1, file.size, f) != file.size || fclose(f) != 0) {
            fail("cannot write", path);
        }
        const fold_links *links = NULL;
        void *storage = get(1, fold_links_storage_size());
        if (fold_links_from_memory(file.data, file.size, storage, fold_links_storage_size(), &links) != FOLD_OK) {
            fail("the library refuses the links", path);
        }
        check_costs(m, links);
        wrong += tables_only ? 0u : check_scores(argv[1], links, profiles[p]);
        for (size_t i = 0; i < (size_t)MAX_LANGUAGES * MAX_LANGUAGES; i++) {
            free(m->costs[i / MAX_LANGUAGES][i % MAX_LANGUAGES]);
        }
        free(m->background);
        free(m->rows);
        free(m);
        free(storage);
        free(file.data);
    }
    if (!tables_only) {
        puts(wrong == 0 ? "every score matches the reference" : "FAIL: scores differ from the reference");
    }
    return wrong != 0;
}
