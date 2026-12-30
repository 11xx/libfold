#ifndef FOLD_LINKS_H
#define FOLD_LINKS_H

#include "fold_internal.h"

/* The links file, whose layout is in data/LINKS.md. */
enum {
    FOLD_LINKS_VERSION = 3,
    FOLD_LINK_CLASSES = 30,
    FOLD_LINK_LANES = 32, /* The classes with padding, so that a row fills whole vectors. */
    FOLD_LINK_SHIFT = 15, /* Fraction bits of a stored penalty, whose whole part counts sixteenths. */
    FOLD_LINK_FLOOR = 332, /* The most a link can cost, in sixteenths. */
    FOLD_LINK_CAP = (FOLD_LINK_FLOOR + 1) << FOLD_LINK_SHIFT, /* As good as absent. */
    FOLD_LINK_SYMBOLS = 37, /* No letter, a to z, 0 to 9. */
    FOLD_LINK_CODES = FOLD_LINK_SYMBOLS * FOLD_LINK_SYMBOLS,
    FOLD_LINK_UNKNOWN = 221, /* What a letter the language never showed costs in the background. */
    FOLD_LINKS_HEADER = 40,
    FOLD_LINKS_MOST_CHARGE = 32 * FOLD_MATCH_UNIT,
    FOLD_LINKS_LANGUAGE = 12,
    FOLD_LINKS_CUTOFFS = 16,
};

struct fold_links {
    uint32_t digest; /* Tells one links file from another. */
    uint32_t languages;
    uint32_t spellings;
    uint32_t rows;
    uint32_t kinds;
    uint32_t charge; /* What each doubling of the readings of a name takes off a score. */
    uint32_t bitmap; /* Bytes for one bit a spelling. */
    const unsigned char *language; /* code[4], u32 first row, u32 first own value */
    const unsigned char *codes; /* u16 a spelling, ascending. The first is the empty one. */
    const unsigned char *present; /* Which spellings each language has. */
    const unsigned char *scales; /* i32 for each class of each language. */
    const unsigned char *general; /* u24 for each class of each spelling. */
    const unsigned char *masks; /* u32 a row: the classes with a value of their own. */
    const unsigned char *starts; /* u16 a row: its first own value, counted from the language's. */
    const unsigned char *background; /* u8 a row, in sixteenths. */
    const unsigned char *own; /* u24 each. */
    const unsigned char *cutoffs; /* name[8], i32 for review, i32 for a match */
};

/* The number of the row for a spelling, or UINT32_MAX when the language does not have it. */
uint32_t fold_internal_links_row(const fold_links *links, uint32_t language, uint32_t code);

/* The penalties of a row in each class, and its background cost. */
uint32_t fold_internal_links_expand(const fold_links *links, uint32_t language, uint32_t row, uint32_t code,
                                    uint32_t lanes[FOLD_LINK_LANES]);

/* The cost of a link in sixteenths, from two rows. */
static inline uint32_t fold_internal_link_cost(const uint32_t *restrict a, const uint32_t *restrict b) {
    uint32_t best = UINT32_MAX;
    for (size_t k = 0; k < FOLD_LINK_LANES; k++) {
        uint32_t sum = a[k] + b[k];
        best = sum < best ? sum : best;
    }
    uint32_t cost = (best + (1u << (FOLD_LINK_SHIFT - 1))) >> FOLD_LINK_SHIFT;
    return cost < FOLD_LINK_FLOOR ? cost : FOLD_LINK_FLOOR;
}

/* The number of a letter or digit, or 0 for anything else. */
static inline uint32_t fold_internal_link_symbol(char c) {
    return c >= 'a' && c <= 'z' ? (uint32_t)(c - 'a') + 1u : c >= '0' && c <= '9' ? (uint32_t)(c - '0') + 27u : 0u;
}

static inline uint32_t fold_internal_link_code(uint32_t first, uint32_t second) {
    return first * FOLD_LINK_SYMBOLS + second;
}

/* numbers says what to call each reading, or is NULL to count them. complete is false when readings were left out. */
fold_status fold_internal_match_prepare(const fold_links *links, const fold_allocator *alloc, uint32_t language,
                                        const fold_match_reading *readings, const uint32_t *numbers, size_t count,
                                        bool complete, fold_match_name **out);

/* What the readings of a name take off its scores. */
int32_t fold_internal_match_charge(const fold_match_name *name);

uint32_t fold_internal_links_digest(const unsigned char *data, size_t size);

#endif
