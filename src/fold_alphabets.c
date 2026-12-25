#include "fold_internal.h"

enum {
    GREEK_FIRST = 0x03B1,
    GREEK_LAST = 0x03C9,
    GREEK_STACK_CAP = 64,
};

typedef struct greek_letter {
    fold_unit unit;
    bool diaeresis;
    bool accent;
} greek_letter;

static bool is_basic_greek(uint32_t cp) {
    return cp >= GREEK_FIRST && cp <= GREEK_LAST;
}

static bool is_greek_vowel(uint32_t cp) {
    switch (cp) {
    case 0x03B1u:
    case 0x03B5u:
    case 0x03B7u:
    case 0x03B9u:
    case 0x03BFu:
    case 0x03C5u:
    case 0x03C9u:
        return true;
    default:
        return false;
    }
}

/* Voiceless consonants that make αυ, ευ, ηυ read af, ef, if. */
static bool is_voiceless_greek(uint32_t cp) {
    switch (cp) {
    case 0x03B8u:
    case 0x03BAu:
    case 0x03BEu:
    case 0x03C0u:
    case 0x03C2u:
    case 0x03C3u:
    case 0x03C4u:
    case 0x03C6u:
    case 0x03C7u:
    case 0x03C8u:
        return true;
    default:
        return false;
    }
}

static uint32_t greek_cp_at(const greek_letter *letters, size_t count, size_t i) {
    return i < count ? letters[i].unit.cp : 0u;
}

static bool greek_front_vowel_at(const greek_letter *letters, size_t count, size_t i) {
    uint32_t c = greek_cp_at(letters, count, i);
    if (c == 0x03B5u || c == 0x03B7u || c == 0x03B9u || c == 0x03C5u) {
        return true;
    }
    return (c == 0x03B1u || c == 0x03BFu) && i + 1 < count && letters[i + 1].unit.cp == 0x03B9u &&
           !letters[i + 1].diaeresis;
}

static bool greek_find_pair(const fold_tables *t, const fold_greek_style *st, uint32_t first, uint32_t second,
                            fold_greek_pair *out_pair) {
    for (uint32_t k = 0; k < st->pair_count; ++k) {
        fold_greek_pair pair;
        fold_internal_greek_pair(t, st->pair_first + k, &pair);
        if (pair.first == first && pair.second == second) {
            *out_pair = pair;
            return true;
        }
    }
    return false;
}

static void greek_emit_letters(const fold_tables *t, const fold_greek_style *st, const greek_letter *letters,
                               size_t count, fold_out *out) {
    for (size_t i = 0; i < count; ++i) {
        const greek_letter *a = &letters[i];
        uint32_t cp = a->unit.cp;
        if (!is_basic_greek(cp)) {
            fold_internal_emit_primary(t, &a->unit, out);
            continue;
        }
        if (i + 1 < count && is_basic_greek(letters[i + 1].unit.cp)) {
            const greek_letter *b = &letters[i + 1];
            fold_greek_pair pair;
            bool vowel_pair = is_greek_vowel(cp) && is_greek_vowel(b->unit.cp);
            if (greek_find_pair(t, st, cp, b->unit.cp, &pair) && !(vowel_pair && (b->diaeresis || a->accent))) {
                fold_str text = pair.a;
                if (pair.kind == FOLD_GREEK_PAIR_INITIAL && i > 0) {
                    text = pair.b;
                }
                if (pair.kind == FOLD_GREEK_PAIR_VOICING &&
                    (i + 2 >= count || is_voiceless_greek(greek_cp_at(letters, count, i + 2)))) {
                    text = pair.b;
                }
                fold_internal_out_put_str(out, t, text, a->unit.src);
                ++i;
                continue;
            }
        }
        if (cp == 0x03B3u && (st->front_gamma & 0xFFu) != 0u && greek_front_vowel_at(letters, count, i + 1)) {
            fold_internal_out_put_str(out, t, st->front_gamma, a->unit.src);
            continue;
        }
        fold_internal_out_put_str(out, t, st->letter[cp - GREEK_FIRST], a->unit.src);
    }
}

void fold_internal_greek(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_greek_style st;
    fold_internal_greek_style(t, (uint32_t)(style - 1), &st);

    greek_letter stack_buf[GREEK_STACK_CAP];
    greek_letter *letters = stack_buf;
    size_t alloc_bytes = 0;
    if (n > GREEK_STACK_CAP) {
        if (n > SIZE_MAX / sizeof *letters) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        alloc_bytes = n * sizeof *letters;
        letters = fold_internal_alloc(ctx->alloc, alloc_bytes, alignof(greek_letter));
        if (letters == NULL) {
            out->status = FOLD_NO_MEMORY;
            return;
        }
    }

    size_t count = 0;
    for (size_t k = 0; k < n; ++k) {
        uint32_t cp = u[k].cp;
        if (fold_script_of(u[k].entry) == FOLD_SCRIPT_INHERITED) {
            if (count > 0) {
                if (cp == 0x0308u) {
                    letters[count - 1].diaeresis = true;
                } else if (cp == 0x0301u || cp == 0x0300u || cp == 0x0342u) {
                    letters[count - 1].accent = true;
                }
            }
            continue;
        }
        letters[count] = (greek_letter){
            .unit = u[k],
            .diaeresis = false,
            .accent = false,
        };
        ++count;
    }

    greek_emit_letters(t, &st, letters, count, out);

    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, letters, alloc_bytes, alignof(greek_letter));
    }
}

static bool is_cyrillic_iotated(uint32_t cp) {
    return cp == 0x0435u || cp == 0x0451u || cp == 0x044Eu || cp == 0x044Fu;
}

void fold_internal_cyrillic(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_cyrillic_style st;
    fold_internal_cyrillic_style(t, (uint32_t)(style - 1), &st);

    fold_alpha_range language = {0, 0};
    if ((ctx->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_BE)) != 0u) {
        language = st.be;
    } else if ((ctx->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_SR)) != 0u) {
        language = st.sr;
    } else if ((ctx->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_UK)) != 0u) {
        language = st.uk;
    }

    bool at_start = true;
    for (size_t k = 0; k < n; ++k) {
        if (fold_script_of(u[k].entry) == FOLD_SCRIPT_INHERITED) {
            fold_internal_emit_primary(t, &u[k], out);
            continue;
        }
        if (style >= 1 && u[k].cp == 0x044Au) {
            size_t next = k + 1;
            while (next < n && fold_script_of(u[next].entry) == FOLD_SCRIPT_INHERITED) {
                ++next;
            }
            if (next < n && !is_cyrillic_iotated(u[next].cp)) {
                fold_internal_out_put_cp(out, 'a', u[k].src);
                at_start = false;
                continue;
            }
        }
        fold_alpha_rule rule;
        bool found = fold_internal_find_rule(t, language, u[k].cp, 0, &rule);
        if (!found) {
            found = fold_internal_find_rule(t, st.map, u[k].cp, 0, &rule);
        }
        if (found) {
            fold_internal_out_put_str(out, t, at_start ? rule.initial : rule.medial, u[k].src);
        } else {
            fold_internal_emit_primary(t, &u[k], out);
        }
        at_start = false;
    }
}

void fold_internal_armenian(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool at_start = style != 0;
    for (size_t k = 0; k < n; ++k) {
        if (fold_script_of(u[k].entry) == FOLD_SCRIPT_INHERITED) {
            continue;
        }
        uint32_t cp = u[k].cp;
        fold_alpha_rule rule;
        bool found = style != 0 && k + 1 < n && fold_internal_find_rule(t, t->armenian_eastern, cp, u[k + 1].cp, &rule);
        if (found) {
            fold_internal_out_put_str(out, t, at_start ? rule.initial : rule.medial, u[k].src);
            ++k;
            at_start = false;
            continue;
        }
        if (style == 2) {
            found = fold_internal_find_rule(t, t->armenian_western, cp, 0, &rule);
        }
        if (!found) {
            found = fold_internal_find_rule(t, t->armenian_eastern, cp, 0, &rule);
        }
        if (found) {
            fold_internal_out_put_str(out, t, at_start ? rule.initial : rule.medial, u[k].src);
        } else {
            fold_internal_emit_primary(t, &u[k], out);
        }
        at_start = false;
    }
}

void fold_internal_latin_alt(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_alpha_range table = style == 1 ? t->german : t->umlaut_as_i;
    bool vietnamese = (ctx->mask & fold_mask_of(FOLD_SCRIPT_LATIN_VI)) != 0u;
    for (size_t k = 0; k < n; ++k) {
        bool suppress_dj = vietnamese && (u[k].cp == 0x0111u || u[k].cp == 0x0110u);
        fold_alpha_rule rule;
        if (!suppress_dj && fold_internal_find_rule(t, table, u[k].cp, 0, &rule)) {
            fold_internal_out_put_str(out, t, rule.medial, u[k].src);
        } else {
            fold_internal_emit_primary(t, &u[k], out);
        }
    }
}
