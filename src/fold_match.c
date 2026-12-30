#include "fold_links.h"

/* Rows every name starts with: the empty spelling, and one for spellings that cannot be linked. */
enum {
    ROW_EMPTY = 0,
    ROW_NONE = 1,
    ROW_FIRST = 2,
    UNLINKED = 1000000, /* Above every cost that links can reach. */
    WORD_COST = 4 * 16, /* For a word left over, in sixteenths. */
    PAIRED_COST = 16, /* For each word of the shorter side. */
    MASKS = 1 << FOLD_MATCH_WORDS,
};

/* The spellings that end at a letter: the letter alone, and with the one before it. */
typedef struct place {
    uint16_t one;
    uint16_t two;
} place;

typedef struct stretch {
    uint32_t first; /* In places. */
    uint32_t len;
    int32_t background; /* What the letters cost by themselves, in sixteenths. */
} stretch;

typedef struct reading {
    stretch whole;
    uint32_t first_word; /* In words. */
    uint32_t word_count;
} reading;

/* The arrays follow in one allocation. */
struct fold_match_name {
    size_t size;
    const uint32_t (*rows)[FOLD_LINK_LANES];
    const reading *readings;
    const stretch *stretches; /* The distinct words. */
    const uint16_t *words; /* Numbers of stretches, reading by reading. */
    const place *places;
    uint32_t row_count;
    uint32_t reading_count;
    uint32_t stretch_count;
    uint32_t links_digest; /* Rows of different links files have nothing in common. */
    bool complete;
};

typedef struct name_sizes {
    size_t readings;
    size_t words;
    size_t letters;
    bool complete;
} name_sizes;

typedef struct name_builder {
    const fold_links *links;
    uint32_t language;
    uint32_t (*rows)[FOLD_LINK_LANES];
    uint16_t *codes; /* For each row, its spelling. */
    uint32_t *background;
    uint32_t row_count;
    reading *readings;
    stretch *stretches;
    uint16_t *words;
    place *places;
    uint32_t place_count;
    uint32_t reading_count;
    uint32_t stretch_count;
    uint32_t word_count;
    bool complete;
} name_builder;

static size_t count_letters(const fold_match_reading *text, size_t *words) {
    size_t letters = 0;
    *words = 0;
    for (size_t i = 0; i < text->len; i++) {
        if (text->text[i] != ' ') {
            letters++;
            *words += i == 0 || text->text[i - 1] == ' ' ? 1u : 0u;
        }
    }
    return letters;
}

static bool usable(size_t letters) {
    return letters > 0 && letters <= FOLD_MATCH_LETTERS;
}

/* What the readings within the limits need. */
static name_sizes measure(const fold_match_reading *readings, size_t count) {
    name_sizes sizes = {.complete = true};
    for (size_t i = 0; i < count; i++) {
        size_t words;
        size_t letters = count_letters(&readings[i], &words);
        if (!usable(letters) || sizes.readings == FOLD_MATCH_READINGS) {
            sizes.complete = sizes.complete && letters == 0;
            continue;
        }
        sizes.readings++;
        sizes.words += words;
        sizes.letters += letters;
    }
    return sizes;
}

/* The row of a spelling in this name, added if the language has it. */
static uint32_t put_row(name_builder *b, uint32_t code) {
    for (uint32_t i = ROW_FIRST; i < b->row_count; i++) {
        if (b->codes[i] == code) {
            return i;
        }
    }
    uint32_t row = fold_internal_links_row(b->links, b->language, code);
    if (row == UINT32_MAX) {
        return ROW_NONE;
    }
    uint32_t number = b->row_count++;
    b->codes[number] = (uint16_t)code;
    b->background[number] = fold_internal_links_expand(b->links, b->language, row, code, b->rows[number]);
    return number;
}

/* The cheapest way to write the letters by themselves. */
static int32_t background_cost(const name_builder *b, const place *places, uint32_t len) {
    int32_t before = 0;
    int32_t last = 0;
    for (uint32_t i = 0; i < len; i++) {
        uint32_t one = places[i].one;
        int32_t cost = last + (one == ROW_NONE ? FOLD_LINK_UNKNOWN : (int32_t)b->background[one]);
        if (i > 0 && places[i].two != ROW_NONE) {
            int32_t joined = before + (int32_t)b->background[places[i].two];
            cost = joined < cost ? joined : cost;
        }
        before = last;
        last = cost;
    }
    return last;
}

/* Read letters up to the end, or to a space when a word is asked for. */
static stretch put_stretch(name_builder *b, const char *text, size_t len, bool word) {
    stretch s = {.first = b->place_count};
    uint32_t previous = 0;
    for (size_t i = 0; i < len && !(word && text[i] == ' '); i++) {
        if (text[i] == ' ') {
            continue;
        }
        uint32_t symbol = fold_internal_link_symbol(text[i]);
        place p = {ROW_NONE, ROW_NONE};
        if (symbol != 0) {
            p.one = (uint16_t)put_row(b, fold_internal_link_code(symbol, 0));
            p.two =
                previous != 0 ? (uint16_t)put_row(b, fold_internal_link_code(previous, symbol)) : (uint16_t)ROW_NONE;
        }
        b->complete = b->complete && p.one != ROW_NONE;
        b->places[b->place_count++] = p;
        s.len++;
        previous = symbol;
    }
    s.background = background_cost(b, b->places + s.first, s.len);
    return s;
}

/* The number of a word, sharing one stretch among equal words. */
static uint16_t put_word(name_builder *b, const char *text, size_t len) {
    stretch s = put_stretch(b, text, len, true);
    for (uint32_t i = 0; i < b->stretch_count; i++) {
        const stretch *known = &b->stretches[i];
        if (known->len == s.len && known->background == s.background &&
            memcmp(b->places + known->first, b->places + s.first, s.len * sizeof(place)) == 0) {
            b->place_count = s.first;
            return (uint16_t)i;
        }
    }
    b->stretches[b->stretch_count] = s;
    return (uint16_t)b->stretch_count++;
}

static void put_reading(name_builder *b, const fold_match_reading *text) {
    reading *r = &b->readings[b->reading_count++];
    *r = (reading){.whole = put_stretch(b, text->text, text->len, false), .first_word = b->word_count};
    for (size_t i = 0; i < text->len; i++) {
        if (text->text[i] != ' ' && (i == 0 || text->text[i - 1] == ' ')) {
            b->words[b->word_count++] = put_word(b, text->text + i, text->len - i);
            r->word_count++;
        }
    }
}

/* Lay out the arrays of a name behind its header and copy them there. */
static fold_status pack(const name_builder *b, const fold_allocator *alloc, fold_match_name **out) {
    size_t rows = sizeof(fold_match_name);
    size_t readings = rows + b->row_count * sizeof *b->rows;
    size_t stretches = readings + b->reading_count * sizeof *b->readings;
    size_t places = stretches + b->stretch_count * sizeof *b->stretches;
    size_t words = places + b->place_count * sizeof *b->places;
    size_t size = words + b->word_count * sizeof *b->words;
    unsigned char *base = fold_internal_alloc(alloc, size, alignof(fold_match_name));
    if (base == NULL) {
        return FOLD_NO_MEMORY;
    }
    memcpy(base + rows, b->rows, b->row_count * sizeof *b->rows);
    memcpy(base + readings, b->readings, b->reading_count * sizeof *b->readings);
    memcpy(base + stretches, b->stretches, b->stretch_count * sizeof *b->stretches);
    memcpy(base + places, b->places, b->place_count * sizeof *b->places);
    memcpy(base + words, b->words, b->word_count * sizeof *b->words);
    fold_match_name *name = (void *)base;
    *name = (fold_match_name){
        .size = size,
        .rows = (void *)(base + rows),
        .readings = (const void *)(base + readings),
        .stretches = (const void *)(base + stretches),
        .words = (const void *)(base + words),
        .places = (const void *)(base + places),
        .row_count = b->row_count,
        .reading_count = b->reading_count,
        .stretch_count = b->stretch_count,
        .links_digest = b->links->digest,
        .complete = b->complete,
    };
    *out = name;
    return FOLD_OK;
}

fold_status fold_match_prepare(const fold_links *links, const fold_allocator *alloc, uint32_t language,
                               const fold_match_reading *readings, size_t count, fold_match_name **out) {
    if (links == NULL || out == NULL || language >= links->languages || (readings == NULL && count > 0)) {
        return FOLD_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < count; i++) {
        if (readings[i].text == NULL && readings[i].len > 0) {
            return FOLD_INVALID_ARGUMENT;
        }
    }
    fold_allocator resolved = {0};
    fold_status st = fold_internal_resolve_alloc(alloc, &resolved);
    if (st != FOLD_OK) {
        return st;
    }
    name_sizes sizes = measure(readings, count);
    /* Each letter stands in its reading and in its word, and ends at most two spellings in each. */
    size_t most_rows = ROW_FIRST + 2 * sizes.letters;
    most_rows = most_rows < ROW_FIRST + (size_t)links->spellings ? most_rows : ROW_FIRST + (size_t)links->spellings;
    size_t rows_size = most_rows * sizeof(uint32_t[FOLD_LINK_LANES]);
    size_t background = rows_size;
    size_t readings_at = background + most_rows * sizeof(uint32_t);
    size_t stretches = readings_at + sizes.readings * sizeof(reading);
    size_t places = stretches + sizes.words * sizeof(stretch);
    size_t words = places + 2 * sizes.letters * sizeof(place);
    size_t codes = words + sizes.words * sizeof(uint16_t);
    size_t size = codes + most_rows * sizeof(uint16_t);
    unsigned char *work = fold_internal_alloc(&resolved, size, alignof(fold_match_name));
    if (work == NULL) {
        return FOLD_NO_MEMORY;
    }
    name_builder b = {
        .links = links,
        .language = language,
        .rows = (void *)work,
        .background = (void *)(work + background),
        .readings = (void *)(work + readings_at),
        .stretches = (void *)(work + stretches),
        .places = (void *)(work + places),
        .words = (void *)(work + words),
        .codes = (void *)(work + codes),
        .row_count = ROW_FIRST,
        .complete = sizes.complete,
    };
    uint32_t empty = fold_internal_links_row(links, language, 0);
    b.background[ROW_EMPTY] = fold_internal_links_expand(links, language, empty, 0, b.rows[ROW_EMPTY]);
    b.background[ROW_NONE] = 0;
    memset(b.rows[ROW_NONE], 0, sizeof b.rows[ROW_NONE]);
    for (size_t i = 0; i < count && b.reading_count < sizes.readings; i++) {
        size_t ignored;
        if (usable(count_letters(&readings[i], &ignored))) {
            put_reading(&b, &readings[i]);
        }
    }
    st = pack(&b, &resolved, out);
    fold_internal_free(&resolved, work, size, alignof(fold_match_name));
    return st;
}

void fold_match_free(const fold_allocator *alloc, fold_match_name *name) {
    fold_allocator resolved = {0};
    if (name != NULL && fold_internal_resolve_alloc(alloc, &resolved) == FOLD_OK) {
        fold_internal_free(&resolved, name, name->size, alignof(fold_match_name));
    }
}

typedef struct comparison {
    const fold_match_name *a;
    const fold_match_name *b;
    int32_t *costs; /* For each row of a and each row of b. */
    int32_t *words; /* Scores of pairs of words, INT32_MIN until asked for. */
} comparison;

static int32_t least(int32_t a, int32_t b) {
    return a < b ? a : b;
}

static int32_t most(int32_t a, int32_t b) {
    return a > b ? a : b;
}

/* The evidence that two stretches spell the same sounds, in sixteenths. */
static int32_t score_stretches(const comparison *c, const stretch *a, const stretch *b) {
    const place *pa = c->a->places + a->first;
    const place *pb = c->b->places + b->first;
    size_t width = c->b->row_count;
    /* Cells sit two places in, so that looking two letters back needs no test. */
    int32_t lines[3][FOLD_MATCH_LETTERS + 3];
    for (size_t i = 0; i < 3; i++) {
        for (size_t j = 0; j < b->len + 3u; j++) {
            lines[i][j] = UNLINKED;
        }
    }
    int32_t *line = lines[0];
    int32_t *back = lines[1];
    int32_t *back2 = lines[2];
    const int32_t *none = c->costs + ROW_NONE * width;
    const int32_t *empty = c->costs + ROW_EMPTY * width;
    for (uint32_t i = 0; i <= a->len; i++) {
        const int32_t *one = i > 0 ? c->costs + pa[i - 1].one * width : none;
        const int32_t *two = i > 1 ? c->costs + pa[i - 1].two * width : none;
        line[2] = i == 0 ? 0 : least(UNLINKED, least(back[2] + one[ROW_EMPTY], back2[2] + two[ROW_EMPTY]));
        for (uint32_t j = 1; j <= b->len; j++) {
            uint32_t v1 = pb[j - 1].one;
            uint32_t v2 = pb[j - 1].two;
            int32_t best = least(line[j + 1] + empty[v1], line[j] + empty[v2]);
            best = least(best, back[j + 2] + one[ROW_EMPTY]);
            best = least(best, back[j + 1] + one[v1]);
            best = least(best, back[j] + one[v2]);
            best = least(best, back2[j + 2] + two[ROW_EMPTY]);
            best = least(best, back2[j + 1] + two[v1]);
            best = least(best, back2[j] + two[v2]);
            line[j + 2] = least(best, UNLINKED);
        }
        int32_t *oldest = back2;
        back2 = back;
        back = line;
        line = oldest;
    }
    return a->background + b->background - back[b->len + 2u];
}

static int32_t score_words(const comparison *c, uint32_t a, uint32_t b) {
    int32_t *known = &c->words[(size_t)a * c->b->stretch_count + b];
    if (*known == INT32_MIN) {
        *known = score_stretches(c, &c->a->stretches[a], &c->b->stretches[b]);
    }
    return *known;
}

typedef struct pairing {
    int32_t total; /* The best sum over pairings in any order, with the costs of pairing. */
    int32_t weakest; /* The weakest pair of the complete pairing where it is strongest, or INT32_MIN without one. */
} pairing;

/* Pair the words of two readings. Each word pairs with one other word or stays alone. */
static pairing pair_words(const comparison *c, const reading *a, const reading *b) {
    uint32_t n = a->word_count;
    uint32_t m = b->word_count;
    int32_t totals[MASKS];
    int32_t weakest[MASKS];
    for (uint32_t used = 0; used < 1u << m; used++) {
        totals[used] = used == 0 ? 0 : INT32_MIN;
        weakest[used] = used == 0 ? INT32_MAX : INT32_MIN;
    }
    for (uint32_t i = 0; i < n; i++) {
        int32_t scores[FOLD_MATCH_WORDS];
        for (uint32_t j = 0; j < m; j++) {
            scores[j] = score_words(c, c->a->words[a->first_word + i], c->b->words[b->first_word + j]);
        }
        /* From the fullest set down, so that each set still holds the state before this word. */
        for (uint32_t used = 1u << m; used-- > 0;) {
            int32_t total = totals[used] == INT32_MIN ? INT32_MIN : totals[used] - WORD_COST;
            int32_t weak = INT32_MIN;
            for (uint32_t j = 0; j < m; j++) {
                uint32_t before = used & ~(1u << j);
                /* An unlinked pair is never better than two words left over. */
                if (before == used || scores[j] < -UNLINKED / 2) {
                    continue;
                }
                if (totals[before] != INT32_MIN) {
                    total = most(total, totals[before] + scores[j]);
                }
                weak = most(weak, least(weakest[before], scores[j]));
            }
            totals[used] = total;
            weakest[used] = weak;
        }
    }
    pairing best = {.total = INT32_MIN, .weakest = n == m ? weakest[(1u << m) - 1u] : INT32_MIN};
    for (uint32_t used = 0; used < 1u << m; used++) {
        int32_t left = 0;
        for (uint32_t j = 0; j < m; j++) {
            left += (used >> j & 1u) == 0 ? WORD_COST : 0;
        }
        if (totals[used] != INT32_MIN) {
            best.total = most(best.total, totals[used] - left);
        }
    }
    best.total -= PAIRED_COST * (int32_t)(n < m ? n : m);
    return best;
}

static bool can_pair(const reading *r) {
    return r->word_count >= 2 && r->word_count <= FOLD_MATCH_WORDS;
}

/* The better of the unbroken reading and the paired words, over every pair of readings. */
static int32_t score_names(const comparison *c) {
    int32_t best = INT32_MIN;
    int32_t weakest = INT32_MIN;
    for (uint32_t i = 0; i < c->a->reading_count; i++) {
        const reading *ra = &c->a->readings[i];
        for (uint32_t j = 0; j < c->b->reading_count; j++) {
            const reading *rb = &c->b->readings[j];
            best = most(best, score_stretches(c, &ra->whole, &rb->whole));
            if (can_pair(ra) && can_pair(rb)) {
                pairing words = pair_words(c, ra, rb);
                best = most(best, words.total);
                weakest = most(weakest, words.weakest);
            }
        }
    }
    /* Half of a weakest pair below zero counts, also when the unbroken reading wins. */
    return 2 * best + (weakest != INT32_MIN && weakest < 0 ? weakest : 0);
}

fold_status fold_match_compare(const fold_allocator *alloc, const fold_match_name *a, const fold_match_name *b,
                               fold_match *out) {
    if (a == NULL || b == NULL || out == NULL || a->links_digest != b->links_digest) {
        return FOLD_INVALID_ARGUMENT;
    }
    fold_allocator resolved = {0};
    fold_status st = fold_internal_resolve_alloc(alloc, &resolved);
    if (st != FOLD_OK) {
        return st;
    }
    fold_match match = {.score = INT32_MIN, .complete = a->complete && b->complete};
    if (a->reading_count > 0 && b->reading_count > 0) {
        size_t links = (size_t)a->row_count * b->row_count;
        size_t words = (size_t)a->stretch_count * b->stretch_count;
        size_t size = (links + words) * sizeof(int32_t);
        int32_t *work = fold_internal_alloc(&resolved, size, alignof(int32_t));
        if (work == NULL) {
            return FOLD_NO_MEMORY;
        }
        for (uint32_t i = 0; i < a->row_count; i++) {
            int32_t *line = work + (size_t)i * b->row_count;
            for (uint32_t j = 0; j < b->row_count; j++) {
                line[j] = i == ROW_NONE || j == ROW_NONE ? UNLINKED
                                                         : (int32_t)fold_internal_link_cost(a->rows[i], b->rows[j]);
            }
        }
        for (size_t i = 0; i < words; i++) {
            work[links + i] = INT32_MIN;
        }
        comparison c = {.a = a, .b = b, .costs = work, .words = work + links};
        match.score = score_names(&c);
        match.comparable = true;
        fold_internal_free(&resolved, work, size, alignof(int32_t));
    }
    *out = match;
    return FOLD_OK;
}
