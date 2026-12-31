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
    SAME_NUMBER = 4 * FOLD_MATCH_UNIT, /* What equal ordinals add to a score. */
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

typedef struct word {
    uint16_t stretch;
    uint16_t offset; /* Letters before it in the reading. */
} word;

/* Where a letter stands in the original, end exclusive. */
typedef struct span {
    uint32_t begin;
    uint32_t end;
} span;

typedef struct reading {
    stretch whole;
    uint32_t first_word; /* In words. */
    uint32_t word_count;
    uint32_t number; /* Among the readings given. */
} reading;

/* The arrays follow in one allocation. */
struct fold_match_name {
    size_t size;
    const uint32_t (*rows)[FOLD_LINK_LANES];
    const reading *readings;
    const stretch *stretches; /* The distinct words. */
    const word *words; /* Reading by reading. */
    const place *places;
    const span *spans; /* For the places of whole readings. */
    const uint32_t *background; /* What each row costs by itself. */
    uint32_t row_count;
    uint32_t reading_count;
    uint32_t stretch_count;
    int32_t charge; /* What several readings take off a score, in FOLD_MATCH_UNIT parts. */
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
    word *words;
    place *places;
    span *spans;
    uint32_t place_count;
    uint32_t reading_count;
    uint32_t stretch_count;
    uint32_t word_count;
    bool complete;
} name_builder;

static span span_of(const fold_match_reading *text, size_t i) {
    span s = {.begin = text->source != NULL ? text->source[i] : (uint32_t)i};
    s.end = text->source != NULL && text->source_end != NULL ? text->source_end[i] : s.begin + 1u;
    return s;
}

static bool valid_reading(const fold_match_reading *text) {
    if ((text->text == NULL && text->len > 0) || (text->source == NULL && text->source_end != NULL)) {
        return false;
    }
    for (size_t i = 0; text->source != NULL && i < text->len; i++) {
        span s = span_of(text, i);
        if (s.begin >= s.end) {
            return false;
        }
    }
    return true;
}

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
static stretch put_stretch(name_builder *b, const char *text, size_t len, bool one_word) {
    stretch s = {.first = b->place_count};
    uint32_t previous = 0;
    for (size_t i = 0; i < len && !(one_word && text[i] == ' '); i++) {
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
static uint32_t put_word(name_builder *b, const char *text, size_t len) {
    stretch s = put_stretch(b, text, len, true);
    for (uint32_t i = 0; i < b->stretch_count; i++) {
        const stretch *known = &b->stretches[i];
        if (known->len == s.len && known->background == s.background &&
            memcmp(b->places + known->first, b->places + s.first, s.len * sizeof(place)) == 0) {
            b->place_count = s.first;
            return i;
        }
    }
    b->stretches[b->stretch_count] = s;
    return b->stretch_count++;
}

static void put_reading(name_builder *b, const fold_match_reading *text, uint32_t number) {
    reading *r = &b->readings[b->reading_count++];
    *r = (reading){
        .whole = put_stretch(b, text->text, text->len, false),
        .first_word = b->word_count,
        .number = number,
    };
    uint32_t letters = 0;
    for (size_t i = 0; i < text->len; i++) {
        if (text->text[i] == ' ') {
            continue;
        }
        if (i == 0 || text->text[i - 1] == ' ') {
            uint32_t known = put_word(b, text->text + i, text->len - i);
            b->words[b->word_count++] = (word){(uint16_t)known, (uint16_t)letters};
            r->word_count++;
        }
        b->spans[r->whole.first + letters++] = span_of(text, i);
    }
}

/* A name with many readings has as many chances to look like a stranger, so each doubling of them costs the same. The
 * binary logarithm comes out in 256ths, one squaring for each bit of its fraction. */
static int32_t reading_charge(uint32_t charge, uint32_t readings) {
    static_assert(FOLD_MATCH_READINGS < 1 << 15, "the fraction starts with 16 bits");
    if (readings < 2) {
        return 0;
    }
    uint32_t log = 0;
    uint32_t rest = readings << 16;
    for (; rest >= UINT32_C(2) << 16; rest >>= 1) {
        log += 256;
    }
    for (uint32_t bit = 128; bit > 0; bit >>= 1) {
        rest = (uint32_t)(((uint64_t)rest * rest) >> 16);
        if (rest >= UINT32_C(2) << 16) {
            rest >>= 1;
            log += bit;
        }
    }
    return (int32_t)((charge * log + 128u) >> 8);
}

/* Lay out the arrays of a name behind its header and copy them there. */
static fold_status pack(const name_builder *b, const fold_allocator *alloc, fold_match_name **out) {
    size_t rows = sizeof(fold_match_name);
    size_t readings = rows + b->row_count * sizeof *b->rows;
    size_t stretches = readings + b->reading_count * sizeof *b->readings;
    size_t places = stretches + b->stretch_count * sizeof *b->stretches;
    size_t words = places + b->place_count * sizeof *b->places;
    size_t spans = words + b->word_count * sizeof *b->words;
    size_t background = spans + b->place_count * sizeof *b->spans;
    size_t size = background + b->row_count * sizeof *b->background;
    unsigned char *base = fold_internal_alloc(alloc, size, alignof(fold_match_name));
    if (base == NULL) {
        return FOLD_NO_MEMORY;
    }
    memcpy(base + rows, b->rows, b->row_count * sizeof *b->rows);
    memcpy(base + readings, b->readings, b->reading_count * sizeof *b->readings);
    memcpy(base + stretches, b->stretches, b->stretch_count * sizeof *b->stretches);
    memcpy(base + places, b->places, b->place_count * sizeof *b->places);
    memcpy(base + words, b->words, b->word_count * sizeof *b->words);
    memcpy(base + spans, b->spans, b->place_count * sizeof *b->spans);
    memcpy(base + background, b->background, b->row_count * sizeof *b->background);
    fold_match_name *name = (void *)base;
    *name = (fold_match_name){
        .size = size,
        .rows = (void *)(base + rows),
        .readings = (const void *)(base + readings),
        .stretches = (const void *)(base + stretches),
        .words = (const void *)(base + words),
        .places = (const void *)(base + places),
        .spans = (const void *)(base + spans),
        .background = (const void *)(base + background),
        .row_count = b->row_count,
        .reading_count = b->reading_count,
        .stretch_count = b->stretch_count,
        .links_digest = b->links->digest,
        .charge = reading_charge(b->links->charge, b->reading_count),
        .complete = b->complete,
    };
    *out = name;
    return FOLD_OK;
}

fold_status fold_match_prepare(const fold_links *links, const fold_allocator *alloc, uint32_t language,
                               const fold_match_reading *readings, size_t count, fold_match_name **out) {
    return fold_internal_match_prepare(links, alloc, language, readings, NULL, count, true, out);
}

fold_status fold_internal_match_prepare(const fold_links *links, const fold_allocator *alloc, uint32_t language,
                                        const fold_match_reading *readings, const uint32_t *numbers, size_t count,
                                        bool complete, fold_match_name **out) {
    if (links == NULL || out == NULL || language >= links->languages || (readings == NULL && count > 0) ||
        count > UINT32_MAX) {
        return FOLD_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < count; i++) {
        if (!valid_reading(&readings[i])) {
            return FOLD_INVALID_ARGUMENT;
        }
        if (readings[i].source == NULL && (uint64_t)readings[i].len > UINT32_MAX) {
            return FOLD_OVERFLOW; /* Its bytes can't be counted. */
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
    size_t spans = words + sizes.words * sizeof(word);
    size_t codes = spans + 2 * sizes.letters * sizeof(span);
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
        .spans = (void *)(work + spans),
        .codes = (void *)(work + codes),
        .row_count = ROW_FIRST,
        .complete = complete && sizes.complete,
    };
    uint32_t empty = fold_internal_links_row(links, language, 0);
    b.background[ROW_EMPTY] = fold_internal_links_expand(links, language, empty, 0, b.rows[ROW_EMPTY]);
    b.background[ROW_NONE] = 0;
    memset(b.rows[ROW_NONE], 0, sizeof b.rows[ROW_NONE]);
    memset(b.spans, 0, 2 * sizes.letters * sizeof *b.spans);
    for (size_t i = 0; i < count && b.reading_count < sizes.readings; i++) {
        size_t ignored;
        if (usable(count_letters(&readings[i], &ignored))) {
            put_reading(&b, &readings[i], numbers != NULL ? numbers[i] : (uint32_t)i);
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

int32_t fold_internal_match_charge(const fold_match_name *name) {
    return name->charge;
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
    uint32_t used; /* The words of b that have a partner in the best sum. */
    int8_t partner[FOLD_MATCH_WORDS][MASKS]; /* For a word of a and the words used up to it: its own, or -1. */
} pairing;

/* Pair the words of two readings. Each word pairs with one other word or stays alone. */
static void pair_words(const comparison *c, const reading *a, const reading *b, pairing *out) {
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
            scores[j] = score_words(c, c->a->words[a->first_word + i].stretch, c->b->words[b->first_word + j].stretch);
        }
        /* From the fullest set down, so that each set still holds the state before this word. */
        for (uint32_t used = 1u << m; used-- > 0;) {
            int32_t total = totals[used] == INT32_MIN ? INT32_MIN : totals[used] - WORD_COST;
            int32_t weak = INT32_MIN;
            int8_t partner = -1;
            for (uint32_t j = 0; j < m; j++) {
                uint32_t before = used & ~(1u << j);
                /* An unlinked pair is never better than two words left over. */
                if (before == used || scores[j] < -UNLINKED / 2) {
                    continue;
                }
                if (totals[before] != INT32_MIN && totals[before] + scores[j] > total) {
                    total = totals[before] + scores[j];
                    partner = (int8_t)j;
                }
                weak = most(weak, least(weakest[before], scores[j]));
            }
            totals[used] = total;
            weakest[used] = weak;
            out->partner[i][used] = partner;
        }
    }
    out->total = INT32_MIN;
    out->weakest = n == m ? weakest[(1u << m) - 1u] : INT32_MIN;
    for (uint32_t used = 0; used < 1u << m; used++) {
        int32_t left = 0;
        for (uint32_t j = 0; j < m; j++) {
            left += (used >> j & 1u) == 0 ? WORD_COST : 0;
        }
        if (totals[used] != INT32_MIN && totals[used] - left > out->total) {
            out->total = totals[used] - left;
            out->used = used;
        }
    }
    out->total -= PAIRED_COST * (int32_t)(n < m ? n : m);
}

static bool can_pair(const reading *r) {
    return r->word_count >= 2 && r->word_count <= FOLD_MATCH_WORDS;
}

/* The readings that decide a comparison. */
typedef struct winner {
    const reading *a;
    const reading *b;
    int32_t best; /* In sixteenths. */
    int32_t weakest; /* Over every pair of readings, or INT32_MIN. */
    bool paired;
} winner;

/* The better of the unbroken reading and the paired words, over every pair of readings. */
static winner find_winner(const comparison *c) {
    winner w = {.best = INT32_MIN, .weakest = INT32_MIN};
    pairing words;
    for (uint32_t i = 0; i < c->a->reading_count; i++) {
        const reading *ra = &c->a->readings[i];
        for (uint32_t j = 0; j < c->b->reading_count; j++) {
            const reading *rb = &c->b->readings[j];
            int32_t whole = score_stretches(c, &ra->whole, &rb->whole);
            if (whole > w.best) {
                w = (winner){.a = ra, .b = rb, .best = whole, .weakest = w.weakest};
            }
            if (can_pair(ra) && can_pair(rb)) {
                pair_words(c, ra, rb, &words);
                w.weakest = most(w.weakest, words.weakest);
                if (words.total > w.best) {
                    w = (winner){.a = ra, .b = rb, .best = words.total, .weakest = w.weakest, .paired = true};
                }
            }
        }
    }
    return w;
}

/* Half of a weakest pair below zero counts, also when the unbroken reading wins. In FOLD_MATCH_UNIT parts. */
static int32_t weak_part(const winner *w) {
    return w->weakest != INT32_MIN && w->weakest < 0 ? w->weakest : 0;
}

static size_t work_size(const fold_match_name *a, const fold_match_name *b) {
    return ((size_t)a->row_count * b->row_count + (size_t)a->stretch_count * b->stretch_count) * sizeof(int32_t);
}

/* Work out the cost of every link between two names, in work_size bytes. */
static comparison start(const fold_match_name *a, const fold_match_name *b, int32_t *work) {
    size_t links = (size_t)a->row_count * b->row_count;
    size_t words = (size_t)a->stretch_count * b->stretch_count;
    for (uint32_t i = 0; i < a->row_count; i++) {
        int32_t *line = work + (size_t)i * b->row_count;
        for (uint32_t j = 0; j < b->row_count; j++) {
            line[j] =
                i == ROW_NONE || j == ROW_NONE ? UNLINKED : (int32_t)fold_internal_link_cost(a->rows[i], b->rows[j]);
        }
    }
    for (size_t i = 0; i < words; i++) {
        work[links + i] = INT32_MIN;
    }
    return (comparison){.a = a, .b = b, .costs = work, .words = work + links};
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
        size_t size = work_size(a, b);
        int32_t *work = fold_internal_alloc(&resolved, size, alignof(int32_t));
        if (work == NULL) {
            return FOLD_NO_MEMORY;
        }
        comparison c = start(a, b, work);
        winner w = find_winner(&c);
        match.score = 2 * w.best + weak_part(&w) - a->charge - b->charge;
        match.comparable = true;
        fold_internal_free(&resolved, work, size, alignof(int32_t));
    }
    *out = match;
    return FOLD_OK;
}

/* The parts of an explanation while it is put together. */
typedef struct parts {
    fold_match_part words[FOLD_MATCH_WORDS];
    fold_match_part links[2 * FOLD_MATCH_LETTERS];
    size_t word_count;
    size_t link_count;
} parts;

/* Where letters from up to to stand in the original. No letters stand nowhere: right after the letter before them, or
 * where the word begins that starts at the letter first. */
static span find_span(const fold_match_name *name, const reading *r, uint32_t first, uint32_t from, uint32_t to) {
    const span *spans = name->spans + r->whole.first;
    if (from == to) {
        uint32_t at = from > first ? spans[from - 1].end : spans[first].begin;
        return (span){at, at};
    }
    span all = spans[from];
    for (uint32_t i = from + 1; i < to; i++) {
        all.begin = spans[i].begin < all.begin ? spans[i].begin : all.begin;
        all.end = spans[i].end > all.end ? spans[i].end : all.end;
    }
    return all;
}

static fold_match_part make_part(span a, span b, int32_t sixteenths) {
    return (fold_match_part){a.begin, a.end, b.begin, b.end, 2 * sixteenths};
}

/* The row for the letters that end before at, 0 to 2 of them. */
static uint32_t row_before(const place *places, uint32_t at, uint32_t len) {
    return len == 0 ? ROW_EMPTY : len == 1 ? places[at - 1].one : at > 1 ? places[at - 1].two : ROW_NONE;
}

typedef struct cells {
    int32_t cost[FOLD_MATCH_LETTERS + 1][FOLD_MATCH_LETTERS + 1];
    uint8_t step[FOLD_MATCH_LETTERS + 1][FOLD_MATCH_LETTERS + 1]; /* Letters of a, times 4, and letters of b. */
} cells;

/* Add the links that line up two stretches, which start at the letters at_a and at_b of the winning readings. */
static void add_links(const comparison *c, const winner *w, const stretch *a, uint32_t at_a, const stretch *b,
                      uint32_t at_b, cells *t, parts *out) {
    const place *pa = c->a->places + a->first;
    const place *pb = c->b->places + b->first;
    for (uint32_t i = 0; i <= a->len; i++) {
        for (uint32_t j = 0; j <= b->len; j++) {
            t->cost[i][j] = i + j == 0 ? 0 : UNLINKED;
            t->step[i][j] = 0;
            for (uint32_t step = 1; step < 11; step++) {
                uint32_t d = step >> 2;
                uint32_t e = step & 3u;
                if (e == 3 || d > i || e > j) {
                    continue;
                }
                int32_t cost = t->cost[i - d][j - e] +
                               c->costs[(size_t)row_before(pa, i, d) * c->b->row_count + row_before(pb, j, e)];
                if (cost < t->cost[i][j]) {
                    t->cost[i][j] = cost;
                    t->step[i][j] = (uint8_t)step;
                }
            }
        }
    }
    if (t->cost[a->len][b->len] >= UNLINKED) {
        return;
    }
    size_t count = 0;
    for (uint32_t i = a->len, j = b->len; i + j > 0; count++) {
        uint32_t step = t->step[i][j];
        i -= step >> 2;
        j -= step & 3u;
    }
    out->link_count += count;
    for (uint32_t i = a->len, j = b->len, n = 1; i + j > 0; n++) {
        uint32_t d = t->step[i][j] >> 2;
        uint32_t e = t->step[i][j] & 3u;
        uint32_t row_a = row_before(pa, i, d);
        uint32_t row_b = row_before(pb, j, e);
        int32_t chance = (int32_t)(c->a->background[row_a] + c->b->background[row_b]);
        out->links[out->link_count - n] = make_part(find_span(c->a, w->a, at_a, at_a + i - d, at_a + i),
                                                    find_span(c->b, w->b, at_b, at_b + j - e, at_b + j),
                                                    chance - c->costs[(size_t)row_a * c->b->row_count + row_b]);
        i -= d;
        j -= e;
    }
}

/* Say which words the winning pairing joins, and the links in each pair. */
static void add_words(const comparison *c, const winner *w, cells *t, parts *out) {
    pairing words;
    int8_t partners[FOLD_MATCH_WORDS];
    pair_words(c, w->a, w->b, &words);
    uint32_t used = words.used;
    for (uint32_t i = w->a->word_count; i-- > 0;) {
        partners[i] = words.partner[i][used];
        if (partners[i] >= 0) {
            used &= ~(1u << (uint8_t)partners[i]);
        }
    }
    for (uint32_t i = 0; i < w->a->word_count; i++) {
        if (partners[i] < 0) {
            continue;
        }
        word wa = c->a->words[w->a->first_word + i];
        word wb = c->b->words[w->b->first_word + (uint8_t)partners[i]];
        const stretch *sa = &c->a->stretches[wa.stretch];
        const stretch *sb = &c->b->stretches[wb.stretch];
        out->words[out->word_count++] = make_part(find_span(c->a, w->a, wa.offset, wa.offset, wa.offset + sa->len),
                                                  find_span(c->b, w->b, wb.offset, wb.offset, wb.offset + sb->len),
                                                  score_words(c, wa.stretch, wb.stretch));
        add_links(c, w, sa, wa.offset, sb, wb.offset, t, out);
    }
}

/* Move the parts into storage of their own. */
static fold_status keep_parts(const fold_allocator *alloc, const parts *found, fold_match_detail *detail) {
    size_t count = found->word_count + found->link_count;
    if (count == 0) {
        return FOLD_OK;
    }
    fold_match_part *kept = fold_internal_alloc(alloc, count * sizeof *kept, alignof(fold_match_part));
    if (kept == NULL) {
        return FOLD_NO_MEMORY;
    }
    memcpy(kept, found->words, found->word_count * sizeof *kept);
    memcpy(kept + found->word_count, found->links, found->link_count * sizeof *kept);
    detail->words = kept;
    detail->word_count = found->word_count;
    detail->links = kept + found->word_count;
    detail->link_count = found->link_count;
    return FOLD_OK;
}

fold_status fold_match_explain(const fold_allocator *alloc, const fold_match_name *a, const fold_match_name *b,
                               fold_match_detail *out) {
    if (a == NULL || b == NULL || out == NULL || a->links_digest != b->links_digest) {
        return FOLD_INVALID_ARGUMENT;
    }
    fold_allocator resolved = {0};
    fold_status st = fold_internal_resolve_alloc(alloc, &resolved);
    if (st != FOLD_OK) {
        return st;
    }
    fold_match_detail detail = {.match = {.score = INT32_MIN, .complete = a->complete && b->complete}};
    if (a->reading_count > 0 && b->reading_count > 0) {
        size_t costs = work_size(a, b);
        size_t size = costs + sizeof(cells);
        int32_t *work = fold_internal_alloc(&resolved, size, alignof(int32_t));
        if (work == NULL) {
            return FOLD_NO_MEMORY;
        }
        cells *table = (void *)((unsigned char *)work + costs);
        comparison c = start(a, b, work);
        winner w = find_winner(&c);
        parts found;
        found.word_count = 0;
        found.link_count = 0;
        if (w.paired) {
            add_words(&c, &w, table, &found);
        } else {
            found.words[found.word_count++] =
                make_part(find_span(a, w.a, 0, 0, w.a->whole.len), find_span(b, w.b, 0, 0, w.b->whole.len), w.best);
            add_links(&c, &w, &w.a->whole, 0, &w.b->whole, 0, table, &found);
        }
        detail.match.score = 2 * w.best + weak_part(&w) - a->charge - b->charge;
        detail.match.comparable = true;
        detail.a_reading = w.a->number;
        detail.b_reading = w.b->number;
        detail.paired = w.paired;
        detail.weakest = weak_part(&w);
        detail.charge = a->charge + b->charge;
        st = keep_parts(&resolved, &found, &detail);
        fold_internal_free(&resolved, work, size, alignof(int32_t));
    }
    if (st == FOLD_OK) {
        *out = detail;
    }
    return st;
}

void fold_match_detail_free(const fold_allocator *alloc, fold_match_detail *detail) {
    fold_allocator resolved = {0};
    if (detail != NULL && detail->words != NULL && fold_internal_resolve_alloc(alloc, &resolved) == FOLD_OK) {
        size_t count = detail->word_count + detail->link_count;
        fold_internal_free(&resolved, detail->words, count * sizeof(fold_match_part), alignof(fold_match_part));
        *detail = (fold_match_detail){0};
    }
}

fold_match_answer fold_match_decide(const fold_match *match, const fold_match_cutoffs *cutoffs, uint32_t a_number,
                                    uint32_t b_number) {
    fold_match_answer out = {.score = match->score};
    out.reasons |= match->comparable ? 0u : FOLD_REASON_NO_READING;
    out.reasons |= match->complete ? 0u : FOLD_REASON_INCOMPLETE;
    if (a_number != 0 && b_number != 0) {
        out.reasons |= a_number == b_number ? FOLD_REASON_SAME_NUMBER : FOLD_REASON_OTHER_NUMBER;
    } else if (a_number != b_number) {
        out.reasons |= FOLD_REASON_ONE_NUMBER;
    }
    if ((out.reasons & FOLD_REASON_SAME_NUMBER) != 0 && match->comparable) {
        out.score = out.score < INT32_MAX - SAME_NUMBER ? out.score + SAME_NUMBER : INT32_MAX;
    }
    if ((out.reasons & FOLD_REASON_OTHER_NUMBER) != 0) {
        out.answer = FOLD_ANSWER_NO_MATCH;
    } else if ((out.reasons & (FOLD_REASON_NO_READING | FOLD_REASON_INCOMPLETE)) != 0) {
        out.answer = FOLD_ANSWER_REVIEW;
    } else if (out.score > cutoffs->match && (out.reasons & FOLD_REASON_ONE_NUMBER) == 0) {
        out.answer = FOLD_ANSWER_MATCH;
    } else {
        out.answer = out.score > cutoffs->review ? FOLD_ANSWER_REVIEW : FOLD_ANSWER_NO_MATCH;
    }
    return out;
}
