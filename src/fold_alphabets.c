#include "fold_internal.h"

enum {
    GREEK_FIRST = 0x03B1,
    GREEK_LAST = 0x03C9,
    GREEK_GAMMA = 0x03B3,
    GREEK_IOTA = 0x03B9,
    CYRILLIC_HARD_SIGN = 0x044A,
    LATIN_CAPITAL_D_STROKE = 0x0110,
    LATIN_SMALL_D_STROKE = 0x0111,
    COMBINING_ROUGH = 0x0314,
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
        uint32_t index = st->pair_first + k;
        const unsigned char *pair = t->greek_pairs.data + (size_t)index * 20u;
        if (fold_read_u32(pair, 0) == first && fold_read_u32(pair, 4) == second) {
            fold_internal_greek_pair(t, index, out_pair);
            return true;
        }
    }
    return false;
}

static bool greek_needs_customary(const fold_tables *t, const uint32_t *cps, size_t len) {
    fold_greek_style st;
    fold_internal_greek_style(t, 0, &st);
    for (uint32_t k = 0; k < st.pair_count; k++) {
        fold_greek_pair pair;
        fold_internal_greek_pair(t, st.pair_first + k, &pair);
        if (pair.kind != FOLD_GREEK_PAIR_EDGE && pair.kind != FOLD_GREEK_PAIR_CUSTOMARY) {
            continue;
        }
        for (size_t i = 1; i < len; i++) {
            if ((cps[i - 1] == pair.first || cps[i - 1] + 32u == pair.first) &&
                (cps[i] == pair.second || cps[i] + 32u == pair.second)) {
                return true;
            }
        }
    }
    return false;
}

static bool greek_has_breathing(const fold_tables *t, const uint32_t *cps, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (cps[i] == COMBINING_ROUGH) {
            return true;
        }
        if (cps[i] >= 0x1F00u && cps[i] <= 0x1FFFu) {
            fold_str_view form = fold_internal_decomp_of(t, cps[i]);
            for (size_t pos = 0; pos < form.len;) {
                uint32_t cp = 0;
                pos += fold_internal_decode_utf8(form.data, form.len, pos, &cp);
                if (cp == COMBINING_ROUGH) {
                    return true;
                }
            }
        }
    }
    return false;
}

static bool armenian_needs_formal(const fold_tables *t, const uint32_t *cps, size_t len) {
    for (size_t i = 0; i < len; i++) {
        uint32_t cp = cps[i];
        if (cp >= 0x0531u && cp <= 0x0556u) {
            cp += 0x30u;
        }
        fold_str spelling;
        if (fold_internal_rule_spelling(t, FOLD_SPELLING_ARMENIAN_FORMAL, cp, &spelling)) {
            return true;
        }
        if (i > 0 && fold_internal_rule_spelling(t, FOLD_SPELLING_ARMENIAN_AFTER_VOWEL, cp, &spelling)) {
            uint32_t previous = cps[i - 1];
            if (previous >= 0x0531u && previous <= 0x0556u) {
                previous += 0x30u;
            }
            if (fold_internal_rule_has(t, FOLD_SET_ARMENIAN_VOWELS, previous) ||
                fold_internal_rule_has(t, FOLD_SET_ARMENIAN_PAIR_ENDS, previous) ||
                fold_script_of(fold_internal_entry_for(t, previous)) == FOLD_SCRIPT_INHERITED) {
                return true;
            }
        }
    }
    return false;
}

/* Only distinct letters governed by different conventions can make a subset differ from the combined reading. */
static void latin_subsets(const fold_tables *t, const uint32_t *cps, size_t len, fold_selection *selection) {
    fold_alpha_range range = t->latin_styles[0];
    size_t first_non_ascii = 0;
    while (first_non_ascii < len && cps[first_non_ascii] < 0x80u) {
        first_non_ascii++;
    }
    size_t second = first_non_ascii + 1;
    while (second < len && (cps[second] < 0x80u || cps[second] == cps[first_non_ascii])) {
        second++;
    }
    if (second >= len) {
        return;
    }
    uint32_t first = 0;
    unsigned count = 0;
    bool mixed = false;
    for (size_t k = first_non_ascii; k < len; k++) {
        uint32_t cp = cps[k];
        if (cp < 0x80u || cp == first) {
            continue;
        }
        uint32_t entry = fold_internal_entry_for(t, cp);
        if (fold_family_of(fold_script_of(entry)) != FOLD_SCRIPT_LATIN_ALT) {
            continue;
        }
        if (fold_has_decomp(entry)) {
            fold_str_view form = fold_internal_decomp_of(t, cp);
            if (form.len == 0) {
                continue;
            }
            (void)fold_internal_decode_utf8(form.data, form.len, 0, &cp);
        }
        for (uint32_t i = 0; i < range.count; i++) {
            const unsigned char *row = t->alpha_rules.data + (size_t)(range.begin + i) * 16u;
            if (fold_read_u32(row, 0) != cp) {
                continue;
            }
            uint32_t id = fold_read_u32(row, 4);
            if (!fold_conventions_has(&selection->conventions, id)) {
                continue;
            }
            if (first == 0) {
                first = cp;
            }
            mixed |= first != cp;
            unsigned j = 0;
            while (j < count && selection->latin_ids[j] != id) {
                j++;
            }
            if (j == count && count < FOLD_LATIN_CHOICES) {
                selection->latin_ids[count++] = (uint8_t)id;
            }
        }
    }
    if (mixed && count > 1) {
        selection->latin_extra = (uint8_t)((1u << count) - 2u);
    }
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
    if (tag.len != 2) {
        return 0;
    }
    static const struct {
        char code[3];
        uint32_t id;
    } languages[] = {
        {"uk", FOLD_ID_CYRILLIC_UKRAINIAN}, {"be", FOLD_ID_CYRILLIC_BELARUSIAN}, {"mk", FOLD_ID_CYRILLIC_MACEDONIAN},
        {"bg", FOLD_ID_CYRILLIC_BULGARIAN}, {"kk", FOLD_ID_CYRILLIC_KAZAKH},     {"uz", FOLD_ID_CYRILLIC_UZBEK},
        {"ru", FOLD_ID_CYRILLIC_RUSSIAN},   {"sr", FOLD_ID_CYRILLIC_SERBIAN},
    };
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++) {
        if (memcmp(tag.data, languages[i].code, 2) == 0) {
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

/* The extra pass chooses a national reading per word. A single selected convention supplies its own language. */
static void prepare_cyrillic(const fold_tables *t, const uint32_t *cps, size_t len, fold_selection *selection) {
    fold_convention_set *national = &selection->styles[FOLD_SCRIPT_CYRILLIC][3];
    uint32_t selected = 0;
    for (uint32_t id = FOLD_ID_CYRILLIC_UKRAINIAN; id <= FOLD_ID_CYRILLIC_SERBIAN; id++) {
        if (fold_conventions_has(national, id)) {
            if (selected != 0) {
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

/* A pass that repeats another selected reading on every word can be skipped for the whole text. */
void fold_internal_prepare_alphabets(const fold_tables *t, const uint32_t *cps, size_t len, uint32_t mask,
                                     fold_selection *selection) {
    uint32_t cyrillic = fold_mask_of(FOLD_SCRIPT_CYRILLIC) | fold_mask_of(FOLD_SCRIPT_CYRILLIC_UK) |
                        fold_mask_of(FOLD_SCRIPT_CYRILLIC_SR) | fold_mask_of(FOLD_SCRIPT_CYRILLIC_BE);
    if ((mask & cyrillic) != 0u) {
        prepare_cyrillic(t, cps, len, selection);
    }
    if ((mask & (fold_mask_of(FOLD_SCRIPT_LATIN_ALT) | fold_mask_of(FOLD_SCRIPT_LATIN_VI_ALT))) != 0u &&
        fold_internal_selected(selection, FOLD_SCRIPT_LATIN_ALT, 1)) {
        latin_subsets(t, cps, len, selection);
    }
    if ((mask & fold_mask_of(FOLD_SCRIPT_ARMENIAN)) != 0u &&
        fold_internal_selected(selection, FOLD_SCRIPT_ARMENIAN, 1) && !armenian_needs_formal(t, cps, len)) {
        fold_conventions_remove(&selection->styles[FOLD_SCRIPT_ARMENIAN][3], FOLD_ID_ARMENIAN_FORMAL);
    }
    if ((mask & fold_mask_of(FOLD_SCRIPT_GREEK)) != 0u) {
        fold_convention_set *extra = &selection->styles[FOLD_SCRIPT_GREEK][3];
        if (fold_conventions_has(extra, FOLD_ID_GREEK_ANCIENT) && greek_has_breathing(t, cps, len)) {
            fold_conventions_remove(extra, FOLD_ID_GREEK_CUSTOMARY);
        } else {
            fold_conventions_remove(extra, FOLD_ID_GREEK_ANCIENT);
            if (fold_internal_selected(selection, FOLD_SCRIPT_GREEK, 1) && !greek_needs_customary(t, cps, len)) {
                fold_conventions_remove(extra, FOLD_ID_GREEK_CUSTOMARY);
            }
        }
    }
}

static void greek_ancient(const fold_tables *t, const fold_unit *u, size_t n, fold_out *out) {
    size_t base = 0;
    size_t post = n;
    fold_str h = 0;
    for (size_t i = 0; i < n; i++) {
        if (fold_script_of(u[i].entry) != FOLD_SCRIPT_INHERITED) {
            base = i;
        } else if (fold_internal_rule_spelling(t, FOLD_SPELLING_GREEK_BREATHING, u[i].cp, &h)) {
            if (fold_internal_rule_has(t, FOLD_SET_GREEK_ROUGH_AFTER, u[base].cp)) {
                post = base;
            } else if (base <= 1 && fold_internal_rule_has(t, FOLD_SET_GREEK_VOWELS, u[0].cp)) {
                fold_internal_out_put_str(out, t, h, u[0].src);
            }
            break;
        }
    }
    for (size_t i = 0; i < n; i++) {
        fold_internal_emit_primary(t, &u[i], out);
        if (i == post) {
            fold_internal_out_put_str(out, t, h, u[i].src);
        }
    }
}

static void greek_emit_letters(const fold_tables *t, const fold_greek_style *st, const greek_letter *letters,
                               size_t count, bool customary, fold_out *out) {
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
            bool separate = (b->diaeresis || a->accent) && fold_internal_rule_has(t, FOLD_SET_GREEK_VOWELS, cp) &&
                            fold_internal_rule_has(t, FOLD_SET_GREEK_VOWELS, b->unit.cp);
            if (greek_find_pair(t, st, cp, b->unit.cp, &pair) && !separate &&
                (pair.kind != FOLD_GREEK_PAIR_CUSTOMARY || (customary && i == 0))) {
                fold_str text = pair.a;
                if (i > 0 && (pair.kind == FOLD_GREEK_PAIR_INITIAL ||
                              (pair.kind == FOLD_GREEK_PAIR_EDGE && (customary || i + 2 != count)))) {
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
    if (style == 3 && fold_conventions_has(&ctx->selection->styles[FOLD_SCRIPT_GREEK][3], FOLD_ID_GREEK_ANCIENT)) {
        greek_ancient(t, u, n, out);
        return;
    }
    fold_internal_greek_style(t, style == 2 ? 1u : 0u, &st);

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

    greek_emit_letters(t, &st, letters, count, style == 3, out);

    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, letters, alloc_bytes, alignof(greek_letter));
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

void fold_internal_armenian(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool after_vowel = false;
    bool at_start =
        style != 0 && !(n == 2 && fold_internal_rule_pair(t, FOLD_PAIRS_ARMENIAN_PLAIN_INITIAL, u[0].cp, u[1].cp));
    for (size_t k = 0; k < n; ++k) {
        if (fold_script_of(u[k].entry) == FOLD_SCRIPT_INHERITED) {
            continue;
        }
        uint32_t cp = u[k].cp;
        fold_alpha_rule rule;
        bool found = style != 0 && k + 1 < n && fold_internal_rule_has(t, FOLD_SET_ARMENIAN_PAIR_STARTS, cp) &&
                     fold_internal_find_rule(t, t->armenian_eastern, cp, u[k + 1].cp, &rule);
        if (found) {
            fold_internal_out_put_str(out, t, at_start ? rule.initial : rule.medial, u[k].src);
            ++k;
            at_start = false;
            after_vowel = true;
            continue;
        }
        fold_str formal;
        if (style == 3 &&
            (fold_internal_rule_spelling(t, FOLD_SPELLING_ARMENIAN_FORMAL, cp, &formal) ||
             (after_vowel && fold_internal_rule_spelling(t, FOLD_SPELLING_ARMENIAN_AFTER_VOWEL, cp, &formal)))) {
            fold_internal_out_put_str(out, t, formal, u[k].src);
            after_vowel = fold_internal_rule_has(t, FOLD_SET_ARMENIAN_VOWELS, cp);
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
        after_vowel = style == 3 && fold_internal_rule_has(t, FOLD_SET_ARMENIAN_VOWELS, cp);
    }
}

/* Conventions that share a style agree on a letter, so every selected one that spells it is credited. */
static bool find_latin_spelling(const fold_ctx *ctx, fold_alpha_range table, uint32_t cp, int style, fold_str *out,
                                fold_convention_set *used) {
    bool found = false;
    for (uint32_t i = 0; i < table.count; ++i) {
        const unsigned char *rule = ctx->tables->alpha_rules.data + (size_t)(table.begin + i) * 16u;
        uint32_t convention = fold_read_u32(rule, 4);
        if (fold_read_u32(rule, 0) == cp && fold_conventions_has(&ctx->selection->conventions, convention)) {
            if (style >= 3) {
                unsigned subset = (unsigned)style - 2u;
                unsigned j = 0;
                while (subset != 0 && ((subset & 1u) == 0u || ctx->selection->latin_ids[j] != convention)) {
                    subset >>= 1;
                    j++;
                }
                if (subset == 0) {
                    continue;
                }
            }
            *out = fold_read_u32(rule, 12);
            fold_conventions_add(used, convention);
            found = true;
        }
    }
    return found;
}

void fold_internal_latin_alt(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_alpha_range table = t->latin_styles[style == 2 ? 1 : 0];
    uint32_t vietnamese_letters = fold_mask_of(FOLD_SCRIPT_LATIN_VI) | fold_mask_of(FOLD_SCRIPT_LATIN_VI_ALT);
    bool vietnamese = (ctx->mask & vietnamese_letters) != 0u;
    for (size_t k = 0; k < n; ++k) {
        bool suppress_dj = vietnamese && (u[k].cp == LATIN_SMALL_D_STROKE || u[k].cp == LATIN_CAPITAL_D_STROKE);
        fold_str spelling = 0;
        if (!suppress_dj && find_latin_spelling(ctx, table, u[k].cp, style, &spelling, &out->conventions)) {
            fold_internal_out_put_str(out, t, spelling, u[k].src);
        } else {
            fold_internal_emit_primary(t, &u[k], out);
        }
    }
}
