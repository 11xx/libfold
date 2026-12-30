#include "check.h"
#include "fold_links.h"

#include <stdalign.h>
#include <stdint.h>

/* A small links file with made-up weights, and a second, slower way to work out every score from its definition. */
enum {
    LANGUAGES = 2,
    LETTERS = 4, /* a to d, and every pair of them. */
    SPELLINGS = 1 + LETTERS + LETTERS * LETTERS,
    MAX_FILE = 8192,
    HALF = 1 << (FOLD_LINK_SHIFT - 1),
};

typedef struct sample {
    unsigned char data[MAX_FILE];
    size_t size;
    uint32_t values[LANGUAGES][SPELLINGS][FOLD_LINK_CLASSES];
    uint32_t background[LANGUAGES][SPELLINGS];
    bool present[LANGUAGES][SPELLINGS];
} sample;

static uint32_t next_random(uint32_t *state) {
    *state = *state * 1664525u + 1013904223u;
    return *state >> 8;
}

static void put(sample *s, uint32_t value, size_t bytes) {
    CHECK(s->size + bytes <= sizeof s->data);
    for (size_t i = 0; i < bytes; i++) {
        s->data[s->size++] = (unsigned char)(value >> (8 * i));
    }
}

static void seal(sample *s) {
    uint32_t digest = fold_internal_links_digest(s->data + 12, s->size - 12);
    for (size_t i = 0; i < 4; i++) {
        s->data[8 + i] = (unsigned char)(digest >> (8 * i));
    }
}

/* In order of code: nothing, a, aa, ab, ac, ad, b, ba and so on. */
static uint32_t code_at(size_t spelling) {
    if (spelling == 0) {
        return 0;
    }
    uint32_t first = (uint32_t)(spelling - 1) / (LETTERS + 1) + 1u;
    return fold_internal_link_code(first, (uint32_t)(spelling - 1) % (LETTERS + 1));
}

/* The second language lacks some pairs of letters and the letter d. */
static void choose_values(sample *s, uint32_t *random, uint32_t masks[LANGUAGES][SPELLINGS],
                          uint32_t general[SPELLINGS][FOLD_LINK_CLASSES],
                          uint32_t scales[LANGUAGES][FOLD_LINK_CLASSES]) {
    for (size_t i = 0; i < SPELLINGS * FOLD_LINK_CLASSES; i++) {
        general[i / FOLD_LINK_CLASSES][i % FOLD_LINK_CLASSES] = next_random(random) % (90u << FOLD_LINK_SHIFT);
    }
    for (size_t l = 0; l < LANGUAGES; l++) {
        for (size_t k = 0; k < FOLD_LINK_CLASSES; k++) {
            scales[l][k] = next_random(random) % (9u << FOLD_LINK_SHIFT);
        }
        for (size_t i = 0; i < SPELLINGS; i++) {
            uint32_t code = code_at(i);
            bool pair = code % FOLD_LINK_SYMBOLS != 0;
            s->present[l][i] = l == 0 || i == 0 || (pair ? next_random(random) % 3u > 0 : code != code_at(16));
            s->background[l][i] = i == 0 ? 0 : 20 + next_random(random) % 60u;
            masks[l][i] = next_random(random) & next_random(random) & ((1u << FOLD_LINK_CLASSES) - 1u);
            for (size_t k = 0; k < FOLD_LINK_CLASSES; k++) {
                s->values[l][i][k] = (masks[l][i] >> k & 1u) != 0 ? next_random(random) % (200u << FOLD_LINK_SHIFT)
                                                                  : general[i][k] + scales[l][k];
            }
        }
    }
}

static void build(sample *s, uint32_t *random) {
    uint32_t masks[LANGUAGES][SPELLINGS];
    uint32_t general[SPELLINGS][FOLD_LINK_CLASSES];
    uint32_t scales[LANGUAGES][FOLD_LINK_CLASSES];
    uint32_t rows[LANGUAGES + 1] = {0};
    uint32_t owns[LANGUAGES + 1] = {0};
    uint32_t starts[LANGUAGES][SPELLINGS];
    s->size = 0;
    choose_values(s, random, masks, general, scales);
    for (size_t l = 0; l < LANGUAGES; l++) {
        rows[l + 1] = rows[l];
        owns[l + 1] = owns[l];
        for (size_t i = 0; i < SPELLINGS; i++) {
            starts[l][i] = owns[l + 1] - owns[l];
            rows[l + 1] += s->present[l][i];
            for (size_t k = 0; k < FOLD_LINK_CLASSES && s->present[l][i]; k++) {
                owns[l + 1] += masks[l][i] >> k & 1u;
            }
        }
    }
    const uint32_t header[] = {0,
                               FOLD_LINKS_VERSION,
                               0,
                               LANGUAGES,
                               SPELLINGS,
                               rows[LANGUAGES],
                               owns[LANGUAGES],
                               (uint32_t)FOLD_LINK_CLASSES | (uint32_t)FOLD_LINK_SHIFT << 8};
    for (size_t i = 0; i < sizeof header / sizeof *header; i++) {
        put(s, header[i], 4);
    }
    memcpy(s->data, "MZFK", 4);
    for (size_t l = 0; l < LANGUAGES; l++) {
        put(s, 'x' | (uint32_t)('a' + l) << 8, 4);
        put(s, rows[l], 4);
        put(s, owns[l], 4);
    }
    for (size_t i = 0; i < SPELLINGS; i++) {
        put(s, code_at(i), 2);
    }
    for (size_t l = 0; l < LANGUAGES; l++) {
        for (size_t i = 0; i < SPELLINGS; i += 8) {
            uint32_t bits = 0;
            for (size_t j = i; j < i + 8 && j < SPELLINGS; j++) {
                bits |= (uint32_t)s->present[l][j] << (j - i);
            }
            put(s, bits, 1);
        }
    }
    for (size_t i = 0; i < LANGUAGES * FOLD_LINK_CLASSES; i++) {
        put(s, scales[i / FOLD_LINK_CLASSES][i % FOLD_LINK_CLASSES], 4);
    }
    for (size_t i = 0; i < SPELLINGS * FOLD_LINK_CLASSES; i++) {
        put(s, general[i / FOLD_LINK_CLASSES][i % FOLD_LINK_CLASSES], 3);
    }
    for (int section = 0; section < 4; section++) {
        for (size_t i = 0; i < LANGUAGES * SPELLINGS; i++) {
            size_t l = i / SPELLINGS;
            size_t j = i % SPELLINGS;
            if (!s->present[l][j]) {
                continue;
            }
            if (section < 3) {
                const uint32_t record[] = {masks[l][j], starts[l][j], s->background[l][j]};
                const size_t sizes[] = {4, 2, 1};
                put(s, record[section], sizes[section]);
            }
            for (size_t k = 0; section == 3 && k < FOLD_LINK_CLASSES; k++) {
                if ((masks[l][j] >> k & 1u) != 0) {
                    put(s, s->values[l][j][k], 3);
                }
            }
        }
    }
    seal(s);
}

static const fold_links *load(const sample *s, void *storage) {
    const fold_links *links = NULL;
    CHECK(fold_links_from_memory(s->data, s->size, storage, fold_links_storage_size(), &links) == FOLD_OK);
    return links;
}

/* The spelling of up to two letters, or -1 when the language does not have it. */
static int spelling_of(const sample *s, size_t language, const char *text, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (text[i] < 'a' || text[i] >= 'a' + LETTERS) {
            return -1;
        }
    }
    int at = len == 0 ? 0 : (text[0] - 'a') * (LETTERS + 1) + 1 + (len == 2 ? text[1] - 'a' + 1 : 0);
    return s->present[language][at] ? at : -1;
}

/* By definition: the least cost over every way to cut both texts into links, or INT32_MAX when there is none. */
static int32_t slow_links(const sample *s, const char *a, size_t n, const char *b, size_t m) {
    if (n == 0 && m == 0) {
        return 0;
    }
    int32_t best = INT32_MAX;
    for (size_t d = 0; d <= 2 && d <= n; d++) {
        for (size_t e = 0; e <= 2 && e <= m; e++) {
            int x = spelling_of(s, 0, a, d);
            int y = spelling_of(s, 1, b, e);
            if (d + e == 0 || x < 0 || y < 0) {
                continue;
            }
            uint32_t sum = UINT32_MAX;
            for (size_t k = 0; k < FOLD_LINK_CLASSES; k++) {
                uint32_t v = s->values[0][x][k] + s->values[1][y][k];
                sum = v < sum ? v : sum;
            }
            int32_t cost = (int32_t)((sum + HALF) >> FOLD_LINK_SHIFT);
            int32_t rest = slow_links(s, a + d, n - d, b + e, m - e);
            cost = cost > FOLD_LINK_FLOOR ? FOLD_LINK_FLOOR : cost;
            best = rest != INT32_MAX && rest + cost < best ? rest + cost : best;
        }
    }
    return best;
}

static int32_t slow_background(const sample *s, size_t language, const char *text, size_t len) {
    if (len == 0) {
        return 0;
    }
    int one = spelling_of(s, language, text, 1);
    int32_t best = (one < 0 ? FOLD_LINK_UNKNOWN : (int32_t)s->background[language][one]) +
                   slow_background(s, language, text + 1, len - 1);
    int two = len > 1 ? spelling_of(s, language, text, 2) : -1;
    if (two >= 0) {
        int32_t cost = (int32_t)s->background[language][two] + slow_background(s, language, text + 2, len - 2);
        best = cost < best ? cost : best;
    }
    return best;
}

typedef struct slow_name {
    char joined[32];
    char words[FOLD_MATCH_WORDS][8];
    size_t count;
} slow_name;

static slow_name split(const char *text) {
    slow_name out = {0};
    size_t joined = 0;
    size_t len = 0;
    for (; *text != '\0'; text++) {
        if (*text == ' ') {
            out.count++;
            len = 0;
        } else {
            out.joined[joined++] = *text;
            out.words[out.count][len++] = *text;
        }
    }
    out.count++;
    return out;
}

static int32_t slow_score(const sample *s, const char *a, const char *b) {
    int32_t cost = slow_links(s, a, strlen(a), b, strlen(b));
    int32_t background = slow_background(s, 0, a, strlen(a)) + slow_background(s, 1, b, strlen(b));
    return background - (cost == INT32_MAX ? 1000000 : cost);
}

/* Every assignment of the words of a, each to one unused word of b or to none. */
static void slow_pairs(const sample *s, const slow_name *a, const slow_name *b, size_t at, uint32_t used, int32_t total,
                       int32_t weakest, size_t paired, int32_t *best, int32_t *strongest) {
    if (at == a->count) {
        total -= 64 * (int32_t)(b->count - paired);
        *best = total > *best ? total : *best;
        if (paired == a->count && paired == b->count && weakest > *strongest) {
            *strongest = weakest;
        }
        return;
    }
    slow_pairs(s, a, b, at + 1, used, total - 64, weakest, paired, best, strongest);
    for (size_t j = 0; j < b->count; j++) {
        if ((used >> j & 1u) == 0) {
            int32_t v = slow_score(s, a->words[at], b->words[j]);
            if (v > -500000) {
                slow_pairs(s, a, b, at + 1, used | 1u << j, total + v, v < weakest ? v : weakest, paired + 1, best,
                           strongest);
            }
        }
    }
}

static int32_t slow_match(const sample *s, const char *const *a, size_t n, const char *const *b, size_t m) {
    int32_t best = INT32_MIN;
    int32_t strongest = INT32_MIN;
    for (size_t i = 0; i < n * m; i++) {
        slow_name x = split(a[i / m]);
        slow_name y = split(b[i % m]);
        int32_t whole = slow_score(s, x.joined, y.joined);
        best = whole > best ? whole : best;
        if (x.count > 1 && y.count > 1) {
            int32_t total = INT32_MIN;
            slow_pairs(s, &x, &y, 0, 0, 0, INT32_MAX, 0, &total, &strongest);
            total -= 16 * (int32_t)(x.count < y.count ? x.count : y.count);
            best = total > best ? total : best;
        }
    }
    return 2 * best + (strongest != INT32_MIN && strongest < 0 ? strongest : 0);
}

static fold_match_name *prepare(const fold_links *links, uint32_t language, const char *const *texts, size_t count) {
    fold_match_reading readings[FOLD_MATCH_READINGS + 2];
    for (size_t i = 0; i < count; i++) {
        readings[i] = (fold_match_reading){texts[i], strlen(texts[i])};
    }
    fold_match_name *name = NULL;
    CHECK(fold_match_prepare(links, NULL, language, readings, count, &name) == FOLD_OK);
    return name;
}

static fold_match compare(const fold_match_name *a, const fold_match_name *b) {
    fold_match forward;
    fold_match backward;
    CHECK(fold_match_compare(NULL, a, b, &forward) == FOLD_OK);
    CHECK(fold_match_compare(NULL, b, a, &backward) == FOLD_OK);
    CHECK(forward.score == backward.score && forward.comparable == backward.comparable &&
          forward.complete == backward.complete);
    return forward;
}

/* Up to seven letters in up to three words; e is in no language. */
static void random_text(uint32_t *random, char out[16]) {
    size_t words = 1 + next_random(random) % 3u;
    size_t at = 0;
    for (size_t w = 0; w < words; w++) {
        if (w > 0) {
            out[at++] = ' ';
        }
        for (size_t len = 1 + next_random(random) % (words == 1 ? 6u : 2u); len > 0; len--) {
            uint32_t letter = next_random(random) % 25u;
            out[at++] = (char)('a' + (letter == 24 ? LETTERS : letter % LETTERS));
        }
    }
    out[at] = '\0';
}

static void test_scores(uint32_t *random) {
    alignas(16) unsigned char storage[256];
    CHECK(fold_links_storage_size() <= sizeof storage);
    for (int file = 0; file < 4; file++) {
        sample s;
        build(&s, random);
        const fold_links *links = load(&s, storage);
        for (int round = 0; round < 150; round++) {
            char texts[4][16];
            for (size_t i = 0; i < 4; i++) {
                random_text(random, texts[i]);
            }
            const char *a[] = {texts[0], texts[1]};
            const char *b[] = {texts[2], texts[3]};
            size_t n = 1 + next_random(random) % 2u;
            size_t m = 1 + next_random(random) % 2u;
            fold_match_name *x = prepare(links, 0, a, n);
            fold_match_name *y = prepare(links, 1, b, m);
            fold_match match = compare(x, y);
            CHECK(match.comparable);
            CHECK_MSG(match.score == slow_match(&s, a, n, b, m), texts[0]);
            fold_match_free(NULL, x);
            fold_match_free(NULL, y);
        }
    }
}

/* Names prepared with different links files cannot be compared. */
static void test_other_links(const fold_links *links, uint32_t *random) {
    alignas(16) unsigned char storage[256];
    sample other;
    build(&other, random);
    fold_match_name *a = prepare(links, 0, (const char *const[]){"ab cd"}, 1);
    fold_match_name *b = prepare(load(&other, storage), 1, (const char *const[]){"ab cd"}, 1);
    fold_match_name *none = prepare(load(&other, storage), 1, NULL, 0);
    fold_match match = {.score = 5};
    CHECK(fold_match_compare(NULL, a, b, &match) == FOLD_INVALID_ARGUMENT && match.score == 5);
    CHECK(fold_match_compare(NULL, none, a, &match) == FOLD_INVALID_ARGUMENT && match.score == 5);
    CHECK(fold_match_compare(NULL, b, none, &match) == FOLD_OK && !match.comparable);
    fold_match_free(NULL, a);
    fold_match_free(NULL, b);
    fold_match_free(NULL, none);
}

static void test_limits(const fold_links *links) {
    char longest[FOLD_MATCH_LETTERS + 2];
    memset(longest, 'a', sizeof longest);
    longest[FOLD_MATCH_LETTERS] = '\0';
    const char *texts[FOLD_MATCH_READINGS + 1];
    for (size_t i = 0; i <= FOLD_MATCH_READINGS; i++) {
        texts[i] = longest;
    }
    fold_match_name *plain = prepare(links, 0, (const char *const[]){"a b"}, 1);
    fold_match_name *full = prepare(links, 0, texts, FOLD_MATCH_READINGS);
    fold_match_name *over = prepare(links, 0, texts, FOLD_MATCH_READINGS + 1);
    CHECK(compare(plain, full).complete && compare(plain, full).comparable);
    CHECK(!compare(plain, over).complete && compare(plain, over).score == compare(plain, full).score);
    fold_match_free(NULL, full);
    fold_match_free(NULL, over);

    longest[FOLD_MATCH_LETTERS] = 'a';
    longest[FOLD_MATCH_LETTERS + 1] = '\0';
    static const struct {
        const char *text;
        bool comparable;
        bool complete;
    } cases[] = {{"", false, true},     {"  ", false, true}, {" a  b ", true, true},
                 {"ab e", true, false}, {"Ab", true, false}, {"a\xC3\xA9", true, false}};
    for (size_t i = 0; i <= sizeof cases / sizeof *cases; i++) {
        bool too_long = i == sizeof cases / sizeof *cases;
        fold_match_name *name = prepare(links, 0, (const char *const[]){too_long ? longest : cases[i].text}, 1);
        fold_match match = compare(plain, name);
        CHECK(match.comparable == (!too_long && cases[i].comparable));
        CHECK(match.complete == (!too_long && cases[i].complete));
        CHECK(match.comparable || match.score == INT32_MIN);
        fold_match_free(NULL, name);
    }
    fold_match_name *none = prepare(links, 0, NULL, 0);
    CHECK(!compare(none, none).comparable && compare(none, none).complete);
    fold_match_free(NULL, none);
    fold_match_free(NULL, plain);

    uint32_t number = 7;
    CHECK(fold_links_language(links, "xb", 2, &number) == FOLD_OK && number == 1);
    CHECK(fold_links_language(links, "xc", 2, &number) == FOLD_INVALID_ARGUMENT && number == 1);
    CHECK(fold_links_language(links, "x", 1, &number) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_links_language(links, "xbxbx", 5, &number) == FOLD_INVALID_ARGUMENT);
    fold_match_name *name = NULL;
    CHECK(fold_match_prepare(links, NULL, LANGUAGES, NULL, 0, &name) == FOLD_INVALID_ARGUMENT && name == NULL);
}

/* Any changed byte is refused. With the checksum put right, a damaged file is refused or stays in bounds. */
static void test_damage(const sample *s, uint32_t *random) {
    alignas(16) unsigned char storage[256];
    const fold_links *links = NULL;
    size_t size = fold_links_storage_size();
    for (size_t cut = 0; cut < s->size; cut += 1 + cut / 8) {
        CHECK(fold_links_from_memory(s->data, cut, storage, size, &links) == FOLD_INVALID_TABLES);
    }
    sample bad = *s;
    for (size_t i = 0; i < s->size; i++) {
        bad.data[i] ^= (unsigned char)(1u << (next_random(random) % 8u));
        CHECK(fold_links_from_memory(bad.data, bad.size, storage, size, &links) == FOLD_INVALID_TABLES);
        bad.data[i] = s->data[i];
    }
    size_t accepted = 0;
    for (int round = 0; round < 3000; round++) {
        size_t at = next_random(random) % (round % 2 == 0 ? 400u : (uint32_t)s->size);
        bad.data[at] = (unsigned char)next_random(random);
        seal(&bad);
        if (fold_links_from_memory(bad.data, bad.size, storage, size, &links) == FOLD_OK) {
            fold_match_name *a = prepare(links, 0, (const char *const[]){"abcd dcba", "a"}, 2);
            fold_match_name *b = prepare(links, links->languages - 1u, (const char *const[]){"ddd bca aa"}, 1);
            compare(a, b);
            fold_match_free(NULL, a);
            fold_match_free(NULL, b);
            accepted++;
        }
        bad = *s;
    }
    CHECK(accepted > 500);
    CHECK(fold_links_from_memory(s->data, s->size, storage, size - 1, &links) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_links_from_memory(NULL, 0, storage, size, &links) == FOLD_INVALID_ARGUMENT);
}

typedef struct counter {
    size_t left;
    size_t live;
} counter;

static void *counted_alloc(void *user, size_t size, size_t align) {
    counter *c = user;
    (void)align;
    if (c->left == 0) {
        return NULL;
    }
    c->left--;
    c->live++;
    return malloc(size);
}

static void counted_free(void *user, void *ptr, size_t old_size, size_t align) {
    counter *c = user;
    (void)old_size;
    (void)align;
    c->live -= ptr != NULL;
    free(ptr);
}

static void test_allocation(const fold_links *links) {
    counter c = {0};
    fold_allocator alloc = {.alloc = counted_alloc, .free = counted_free, .user = &c};
    fold_match_reading reading = {"ab cd", 5};
    for (size_t allowed = 0; allowed <= 3; allowed++) {
        c.left = allowed;
        fold_match_name *name = NULL;
        fold_match match = {.score = 5};
        fold_status prepared = fold_match_prepare(links, &alloc, 0, &reading, 1, &name);
        CHECK(prepared == (allowed < 2 ? FOLD_NO_MEMORY : FOLD_OK) && (name != NULL) == (allowed >= 2));
        if (name != NULL) {
            fold_status compared = fold_match_compare(&alloc, name, name, &match);
            CHECK(compared == (allowed < 3 ? FOLD_NO_MEMORY : FOLD_OK) && (match.score == 5) == (allowed < 3));
        }
        fold_match_free(&alloc, name);
        CHECK(c.live == 0);
    }
}

void test_match(void) {
    uint32_t random = 1;
    alignas(16) unsigned char storage[256];
    sample s;
    build(&s, &random);
    const fold_links *links = load(&s, storage);
    test_scores(&random);
    test_other_links(links, &random);
    test_limits(links);
    test_damage(&s, &random);
    test_allocation(links);
}
