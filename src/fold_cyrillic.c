#define FOLD_DEFINE_CYRILLIC_LANGUAGES
#include "fold_internal.h"

enum {
    CYRILLIC_HARD_SIGN = 0x044A,
};

bool fold_internal_cyrillic_join(const fold_tables *t, const uint32_t *cps, size_t len, size_t i) {
    return i + 1 < len && fold_internal_rule_has(t, FOLD_SET_CYRILLIC_APOSTROPHES, cps[i]) &&
           fold_family_of(fold_script_of(fold_internal_entry_for(t, cps[i + 1]))) == FOLD_SCRIPT_CYRILLIC;
}

typedef struct cyrillic_word {
    char key[128];
    size_t len;
    uint32_t first;
    uint32_t prev;
    uint32_t last;
    uint32_t mask;
    uint32_t clue;
    bool apostrophe;
    bool uzbek;
    bool bulgarian;
    bool zgh;
    bool serbian_override;
} cyrillic_word;

static uint32_t cyrillic_code(const fold_tables *t, fold_str code) {
    fold_str_view tag = fold_pool_view(t, code);
    if (tag.len < 2 || tag.len > 3) {
        return 0;
    }
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++) {
        if (languages[i].code[tag.len] == 0 && memcmp(tag.data, languages[i].code, tag.len) == 0) {
            return languages[i].id;
        }
    }
    return 0;
}

static void cyrillic_record(const fold_tables *t, cyrillic_word *w, uint32_t cp, fold_script script) {
    if (script == FOLD_SCRIPT_INHERITED) {
        return;
    }
    if (fold_family_of(script) != FOLD_SCRIPT_CYRILLIC) {
        w->apostrophe = true;
        return;
    }
    if (w->first == 0) {
        w->first = cp;
    }
    w->mask |= fold_mask_of(script);
    fold_str tag;
    if (script == FOLD_SCRIPT_CYRILLIC_SR && fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_SR, cp, &tag)) {
        w->serbian_override = true;
    }
    if (cp > 0x044Fu && fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_CLUES, cp, &tag)) {
        w->clue = cyrillic_code(t, tag);
    }
    if (cp > 0x044Fu && fold_internal_rule_has(t, FOLD_SET_CYRILLIC_UZ_CLUES, cp)) {
        w->uzbek = true;
    }
    if (w->last == CYRILLIC_HARD_SIGN && !fold_internal_rule_has(t, FOLD_SET_CYRILLIC_IOTATED, cp)) {
        w->bulgarian = true;
    }
    if (fold_internal_rule_has(t, FOLD_SET_CYRILLIC_PAIR_STARTS, w->last)) {
        w->bulgarian |= fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_BG_CLUES, w->last, cp);
        w->zgh |= fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_UK_ZGH, w->last, cp);
    }
    w->prev = w->last;
    w->last = cp;
    if (cp < 0x800u && cp >= 0x80u && w->len <= sizeof w->key - 2) {
        w->key[w->len++] = (char)(0xC0u | (cp >> 6));
        w->key[w->len++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (w->len <= sizeof w->key - 4) {
        w->len += fold_internal_encode_utf8(cp, w->key + w->len);
    } else {
        w->len = sizeof w->key;
    }
}

static uint32_t cyrillic_hint(const fold_tables *t, const cyrillic_word *w, bool *national_only) {
    fold_word match;
    if (w->len < sizeof w->key && fold_internal_find_word(t, &t->cyrillic_words, w->key, w->len, &match)) {
        *national_only = match.value == 0;
        return cyrillic_code(t, *national_only ? match.alternate : match.value);
    }
    if ((w->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_BE)) != 0u) {
        return w->uzbek ? FOLD_ID_CYRILLIC_UZBEK : FOLD_ID_CYRILLIC_BELARUSIAN;
    }
    if (w->clue != 0) {
        return w->clue;
    }
    if ((w->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_SR)) != 0u) {
        return FOLD_ID_CYRILLIC_SERBIAN;
    }
    if ((w->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_UK)) != 0u || w->apostrophe || w->zgh) {
        return FOLD_ID_CYRILLIC_UKRAINIAN;
    }
    if (w->bulgarian) {
        return FOLD_ID_CYRILLIC_BULGARIAN;
    }
    if (fold_internal_rule_has(t, FOLD_SET_CYRILLIC_RU_INITIALS, w->first) ||
        fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_RU_ENDING, w->prev, w->last)) {
        return FOLD_ID_CYRILLIC_RUSSIAN;
    }
    return 0;
}

/* One selected language wins, otherwise words, letters and spelling patterns supply clues in that order.
 * A national_only clue preserves the common spelling. A covered word already has the national form there,
 * unless a serbian_override letter requires a different Latin spelling in the national reading. */
void fold_internal_prepare_cyrillic(const fold_tables *t, const uint32_t *cps, size_t len, fold_selection *selection) {
    fold_convention_set *national = &selection->styles[FOLD_SCRIPT_CYRILLIC][3];
    uint32_t selected = 0;
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++) {
        uint32_t id = languages[i].id;
        if (fold_conventions_has(national, id)) {
            if (selected != 0 && selected != id) {
                selected = 0;
                break;
            }
            selected = id;
        }
    }
    if (selected != 0) {
        selection->cyrillic_hint = selected;
        return;
    }
    bool any = false;
    size_t words = 0;
    for (size_t i = 0; i < len;) {
        if (fold_family_of(fold_script_of(fold_internal_entry_for(t, cps[i]))) != FOLD_SCRIPT_CYRILLIC) {
            i++;
            continue;
        }
        cyrillic_word word = {0};
        do {
            uint32_t cp = cps[i];
            uint32_t entry = fold_internal_entry_for(t, cp);
            fold_script script = fold_script_of(entry);
            if (fold_family_of(script) != FOLD_SCRIPT_CYRILLIC && script != FOLD_SCRIPT_INHERITED &&
                !fold_internal_cyrillic_join(t, cps, len, i)) {
                break;
            }
            if (cp >= 0x0410u && cp <= 0x042Fu) {
                cp += 0x20u;
            } else if (fold_has_decomp(entry)) {
                fold_str_view decomp = fold_internal_decomp_of(t, cp);
                if (decomp.len > 0) {
                    (void)fold_internal_decode_utf8(decomp.data, decomp.len, 0, &cp);
                }
            }
            cyrillic_record(t, &word, cp, script);
            i++;
        } while (i < len);
        bool national_only = false;
        uint32_t hint = cyrillic_hint(t, &word, &national_only);
        if (words++ == 0) {
            selection->cyrillic_hint = hint;
            selection->cyrillic_national_only = national_only;
        } else if (selection->cyrillic_hint != hint || selection->cyrillic_national_only != national_only) {
            selection->cyrillic_mixed = true;
        }
        bool covered = !national_only && fold_internal_selected(selection, FOLD_SCRIPT_CYRILLIC, 1) &&
                       ((hint == FOLD_ID_CYRILLIC_UKRAINIAN && !word.apostrophe && !word.zgh) ||
                        (hint == FOLD_ID_CYRILLIC_SERBIAN && !word.serbian_override));
        any |= !covered && hint != 0 && fold_conventions_has(national, hint);
        if (selection->cyrillic_mixed && any) {
            return;
        }
    }
    if (!any) {
        *national = (fold_convention_set){0};
    }
}

static uint32_t cyrillic_language(const fold_ctx *ctx, const fold_unit *u, size_t n, int style) {
    if (!ctx->selection->cyrillic_mixed) {
        return style == 1 && ctx->selection->cyrillic_national_only ? 0 : ctx->selection->cyrillic_hint;
    }
    cyrillic_word word = {0};
    for (size_t i = 0; i < n; i++) {
        cyrillic_record(ctx->tables, &word, u[i].cp, fold_script_of(u[i].entry));
    }
    bool national_only = false;
    uint32_t hint = cyrillic_hint(ctx->tables, &word, &national_only);
    return style == 1 && national_only ? 0 : hint;
}

static bool national_spelling(const fold_tables *t, uint32_t id, uint32_t prev, uint32_t cp, uint32_t next, bool final,
                              fold_str *text) {
    fold_rule_spelling spellings;
    switch (id) {
    case FOLD_ID_CYRILLIC_UKRAINIAN:
        return fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_UK_ZGH, prev, cp) &&
               fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_UK_ZGH, cp, text);
    case FOLD_ID_CYRILLIC_BELARUSIAN:
        if ((prev == 0 || fold_internal_rule_has(t, FOLD_SET_CYRILLIC_BE_GLIDES, prev)) &&
            fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_BE_INITIAL, cp, text)) {
            return true;
        }
        spellings = FOLD_SPELLING_CYRILLIC_BE;
        break;
    case FOLD_ID_CYRILLIC_BULGARIAN:
        spellings = next == 0 && fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_BG_IA, prev, cp)
                        ? FOLD_SPELLING_CYRILLIC_BG_FINAL
                        : FOLD_SPELLING_CYRILLIC_BG;
        break;
    case FOLD_ID_CYRILLIC_MACEDONIAN:
        spellings = FOLD_SPELLING_CYRILLIC_MK;
        break;
    case FOLD_ID_CYRILLIC_SERBIAN:
        spellings = FOLD_SPELLING_CYRILLIC_SR;
        break;
    case FOLD_ID_CYRILLIC_KAZAKH:
        spellings = FOLD_SPELLING_CYRILLIC_KK;
        break;
    case FOLD_ID_CYRILLIC_UZBEK:
        spellings = FOLD_SPELLING_CYRILLIC_UZ;
        break;
    case FOLD_ID_CYRILLIC_RUSSIAN:
        if (final && fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_RU_ENDING, cp, next)) {
            *text = 0;
            return true;
        }
        if (next == 0 && fold_internal_rule_pair(t, FOLD_PAIRS_CYRILLIC_RU_ENDING, prev, cp)) {
            return fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_RU_FINAL, cp, text);
        }
        if ((prev == 0 || fold_internal_rule_has(t, FOLD_SET_CYRILLIC_RU_YE_AFTER, prev)) &&
            fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_RU_INITIAL, cp, text)) {
            return true;
        }
        spellings = FOLD_SPELLING_CYRILLIC_RU;
        break;
    default:
        return false;
    }
    return fold_internal_rule_spelling(t, spellings, cp, text);
}

/* Cyrillic rows are sorted single letters. The second key of an alphabet row is always zero here. */
static bool cyrillic_letter(const fold_tables *t, fold_alpha_range range, uint32_t cp, bool initial, fold_str *text) {
    const unsigned char *rows = t->alpha_rules.data + (size_t)range.begin * 16u;
    uint32_t lo = 0;
    uint32_t hi = range.count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        const unsigned char *row = rows + (size_t)mid * 16u;
        uint32_t key = fold_read_u32(row, 0);
        if (cp == key) {
            *text = fold_read_u32(row, initial ? 8u : 12u);
            return true;
        }
        if (cp < key) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return false;
}

static void cyrillic_national(const fold_ctx *ctx, const fold_unit *u, size_t n, uint32_t id, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_alpha_range table = {0};
    if (id == 0 && ctx->selection->cyrillic_mixed) {
        id = FOLD_ID_CYRILLIC_RUSSIAN;
    }
    if (!fold_conventions_has(&ctx->selection->styles[FOLD_SCRIPT_CYRILLIC][3], id)) {
        id = 0;
    }
    if (id != 0) {
        fold_conventions_add(&out->conventions, id);
    }
    if (id == FOLD_ID_CYRILLIC_UKRAINIAN || id == FOLD_ID_CYRILLIC_MACEDONIAN || id == FOLD_ID_CYRILLIC_SERBIAN) {
        fold_cyrillic_style common;
        fold_internal_cyrillic_style(t, 0, &common);
        table = id == FOLD_ID_CYRILLIC_UKRAINIAN ? common.uk : common.sr;
    }
    uint32_t prev = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t cp = u[i].cp;
        if (fold_script_of(u[i].entry) == FOLD_SCRIPT_INHERITED) {
            fold_internal_emit_primary(t, &u[i], out);
            continue;
        }
        if ((id == FOLD_ID_CYRILLIC_UKRAINIAN || id == FOLD_ID_CYRILLIC_BELARUSIAN) &&
            fold_internal_rule_has(t, FOLD_SET_CYRILLIC_APOSTROPHES, cp)) {
            prev = cp;
            continue;
        }
        size_t j = i + 1;
        while (j < n && fold_script_of(u[j].entry) == FOLD_SCRIPT_INHERITED) {
            j++;
        }
        uint32_t next = j < n ? u[j].cp : 0;
        fold_str text;
        if (national_spelling(t, id, prev, cp, next, j + 1 == n, &text) ||
            (table.count != 0 && cyrillic_letter(t, table, cp, prev == 0, &text))) {
            fold_internal_out_put_str(out, t, text, u[i].src);
        } else {
            fold_internal_emit_primary(t, &u[i], out);
        }
        prev = cp;
    }
}

void fold_internal_cyrillic(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    uint32_t id = style == 2 ? 0 : cyrillic_language(ctx, u, n, style);
    if (style == 3) {
        cyrillic_national(ctx, u, n, id, out);
        return;
    }
    fold_cyrillic_style st;
    fold_internal_cyrillic_style(t, (uint32_t)(style - 1), &st);
    fold_alpha_range language = {0};
    bool be_common = false;
    if (id == FOLD_ID_CYRILLIC_UKRAINIAN) {
        language = st.uk;
    } else if (id == FOLD_ID_CYRILLIC_BELARUSIAN) {
        be_common = (ctx->mask & fold_mask_of(FOLD_SCRIPT_CYRILLIC_BE)) == 0;
        language = st.be;
    } else if (id == FOLD_ID_CYRILLIC_SERBIAN || id == FOLD_ID_CYRILLIC_MACEDONIAN) {
        language = st.sr;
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
        fold_str text;
        if ((be_common && fold_internal_rule_spelling(t, FOLD_SPELLING_CYRILLIC_BE_COMMON, u[k].cp, &text)) ||
            (language.count != 0 && cyrillic_letter(t, language, u[k].cp, at_start, &text)) ||
            cyrillic_letter(t, st.map, u[k].cp, at_start, &text)) {
            fold_internal_out_put_str(out, t, text, u[k].src);
        } else {
            fold_internal_emit_primary(t, &u[k], out);
        }
        at_start = false;
    }
}
