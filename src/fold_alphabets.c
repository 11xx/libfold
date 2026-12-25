#include "fold_internal.h"

enum {
    GREEK_FIRST = 0x03B1,
    GREEK_LAST = 0x03C9,
    GREEK_GAMMA = 0x03B3,
    GREEK_IOTA = 0x03B9,
    CYRILLIC_HARD_SIGN = 0x044A,
    LATIN_CAPITAL_D_STROKE = 0x0110,
    LATIN_SMALL_D_STROKE = 0x0111,
    COMBINING_GRAVE = 0x0300,
    COMBINING_ACUTE = 0x0301,
    COMBINING_DIAERESIS = 0x0308,
    COMBINING_PERISPOMENI = 0x0342,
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

static uint32_t greek_cp_at(const greek_letter *letters, size_t count, size_t i) {
    return i < count ? letters[i].unit.cp : 0u;
}

static bool greek_front_vowel_at(const fold_tables *t, const greek_letter *letters, size_t count, size_t i) {
    uint32_t c = greek_cp_at(letters, count, i);
    if (fold_internal_rule_has(t, FOLD_SET_GREEK_FRONT_VOWELS, c)) {
        return true;
    }
    return fold_internal_rule_has(t, FOLD_SET_GREEK_FRONT_BEFORE_IOTA, c) && i + 1 < count &&
           letters[i + 1].unit.cp == GREEK_IOTA && !letters[i + 1].diaeresis;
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
            bool vowel_pair = fold_internal_rule_has(t, FOLD_SET_GREEK_VOWELS, cp) &&
                              fold_internal_rule_has(t, FOLD_SET_GREEK_VOWELS, b->unit.cp);
            if (greek_find_pair(t, st, cp, b->unit.cp, &pair) && !(vowel_pair && (b->diaeresis || a->accent))) {
                fold_str text = pair.a;
                if (pair.kind == FOLD_GREEK_PAIR_INITIAL && i > 0) {
                    text = pair.b;
                }
                if (pair.kind == FOLD_GREEK_PAIR_VOICING &&
                    (i + 2 >= count ||
                     fold_internal_rule_has(t, FOLD_SET_GREEK_VOICELESS, greek_cp_at(letters, count, i + 2)))) {
                    text = pair.b;
                }
                fold_internal_out_put_str(out, t, text, a->unit.src);
                ++i;
                continue;
            }
        }
        if (cp == GREEK_GAMMA && (st->front_gamma & 0xFFu) != 0u && greek_front_vowel_at(t, letters, count, i + 1)) {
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
                if (cp == COMBINING_DIAERESIS) {
                    letters[count - 1].diaeresis = true;
                } else if (cp == COMBINING_ACUTE || cp == COMBINING_GRAVE || cp == COMBINING_PERISPOMENI) {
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
        if (style >= 1 && u[k].cp == CYRILLIC_HARD_SIGN) {
            size_t next = k + 1;
            while (next < n && fold_script_of(u[next].entry) == FOLD_SCRIPT_INHERITED) {
                ++next;
            }
            if (next < n && !fold_internal_rule_has(t, FOLD_SET_CYRILLIC_IOTATED, u[next].cp)) {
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

/* Conventions that share a style agree on a letter, so every selected one that spells it is credited. */
static bool find_latin_spelling(const fold_ctx *ctx, fold_alpha_range table, uint32_t cp, fold_str *out,
                                fold_convention_set *used) {
    bool found = false;
    for (uint32_t i = 0; i < table.count; ++i) {
        const unsigned char *rule = ctx->tables->alpha_rules.data + (size_t)(table.begin + i) * 16u;
        uint32_t convention = fold_read_u32(rule, 4);
        if (fold_read_u32(rule, 0) == cp && fold_conventions_has(&ctx->selection->conventions, convention)) {
            *out = fold_read_u32(rule, 12);
            fold_conventions_add(used, convention);
            found = true;
        }
    }
    return found;
}

void fold_internal_latin_alt(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_alpha_range table = t->latin_styles[style - 1];
    uint32_t vietnamese_letters = fold_mask_of(FOLD_SCRIPT_LATIN_VI) | fold_mask_of(FOLD_SCRIPT_LATIN_VI_ALT);
    bool vietnamese = (ctx->mask & vietnamese_letters) != 0u;
    for (size_t k = 0; k < n; ++k) {
        bool suppress_dj = vietnamese && (u[k].cp == LATIN_SMALL_D_STROKE || u[k].cp == LATIN_CAPITAL_D_STROKE);
        fold_str spelling = 0;
        if (!suppress_dj && find_latin_spelling(ctx, table, u[k].cp, &spelling, &out->conventions)) {
            fold_internal_out_put_str(out, t, spelling, u[k].src);
        } else {
            fold_internal_emit_primary(t, &u[k], out);
        }
    }
}
