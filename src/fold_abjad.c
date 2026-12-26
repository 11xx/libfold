#include "fold_internal.h"

enum {
    ABJAD_CONST_ARABIC_ARTICLE = 0,
    ABJAD_CONST_ARABIC_WAW = 3,
    ABJAD_CONST_ARABIC_YEH = 6,
    ABJAD_CONST_ARABIC_MARBUTA = 9,
    ABJAD_CONST_HEBREW_FINAL_HE = 12,
    ABJAD_STACK_CAP = 64,
    ABJAD_VOWEL_CAP = 16,
    ABJAD_KEY_CAP = 127,
};

typedef struct abjad_letter {
    fold_abjad_char ch;
    uint32_t cp;
    uint32_t src;
    char vowel[ABJAD_VOWEL_CAP];
    size_t vowel_len;
    bool shadda;
    bool sukun;
    bool dagesh;
    bool shin_dot;
    bool sin_dot;
    bool geresh;
    bool sheva;
} abjad_letter;

static bool is_abjad_mark(fold_abjad_role r) {
    return r >= FOLD_ABJAD_VOWEL;
}

static void append_vowel(abjad_letter *l, fold_str_view v) {
    size_t avail = ABJAD_VOWEL_CAP - l->vowel_len;
    size_t copy = v.len < avail ? v.len : avail;
    if (copy > 0) {
        memcpy(l->vowel + l->vowel_len, v.data, copy);
        l->vowel_len += copy;
    }
}

static size_t collect_abjad_letters(const fold_tables *t, const fold_unit *u, size_t n, abjad_letter *word,
                                    bool *out_pointed) {
    size_t count = 0;
    *out_pointed = false;
    for (size_t k = 0; k < n; ++k) {
        fold_abjad_char c;
        if (!fold_internal_abjad_char(t, u[k].cp, &c) || c.role == FOLD_ABJAD_NONE) {
            continue;
        }
        fold_abjad_role role = (fold_abjad_role)c.role;
        if (!is_abjad_mark(role)) {
            word[count] = (abjad_letter){
                .ch = c,
                .cp = u[k].cp,
                .src = u[k].src,
            };
            ++count;
            continue;
        }
        if (count == 0) {
            continue;
        }
        abjad_letter *l = &word[count - 1];
        switch (role) {
        case FOLD_ABJAD_VOWEL:
            append_vowel(l, fold_pool_view(t, c.value[0]));
            *out_pointed = true;
            break;
        case FOLD_ABJAD_SHADDA:
            l->shadda = true;
            break;
        case FOLD_ABJAD_SUKUN:
            l->sukun = true;
            break;
        case FOLD_ABJAD_DAGESH:
            l->dagesh = true;
            break;
        case FOLD_ABJAD_SHIN_DOT:
            l->shin_dot = true;
            break;
        case FOLD_ABJAD_SIN_DOT:
            l->sin_dot = true;
            break;
        case FOLD_ABJAD_GERESH:
            l->geresh = true;
            break;
        case FOLD_ABJAD_SHEVA:
            l->sheva = true;
            *out_pointed = true;
            break;
        case FOLD_ABJAD_NONE:
        case FOLD_ABJAD_CONSONANT:
        case FOLD_ABJAD_ALEF:
        case FOLD_ABJAD_AIN:
        case FOLD_ABJAD_WAW:
        case FOLD_ABJAD_YEH:
        case FOLD_ABJAD_MAKSURA:
        case FOLD_ABJAD_MARBUTA:
        case FOLD_ABJAD_HAMZA:
        case FOLD_ABJAD_VOWEL_LETTER:
        case FOLD_ABJAD_HE:
        case FOLD_ABJAD_SHIN:
        case FOLD_ABJAD_RAFE:
            break;
        }
    }
    return count;
}

static abjad_letter *alloc_letters(const fold_ctx *ctx, size_t n, abjad_letter *stack_buf, size_t *out_bytes,
                                   fold_out *out) {
    *out_bytes = 0;
    if (n <= ABJAD_STACK_CAP) {
        return stack_buf;
    }
    if (n > SIZE_MAX / sizeof *stack_buf) {
        out->status = FOLD_OVERFLOW;
        return NULL;
    }
    size_t bytes = n * sizeof *stack_buf;
    abjad_letter *buf = fold_internal_alloc(ctx->alloc, bytes, alignof(abjad_letter));
    if (buf == NULL) {
        out->status = FOLD_NO_MEMORY;
        return NULL;
    }
    *out_bytes = bytes;
    return buf;
}

static bool ends_with_vowel(const fold_out *out, size_t start) {
    if (out->len <= start) {
        return false;
    }
    uint32_t c = fold_internal_out_last_ascii(out);
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}

static bool is_consonant_role(fold_abjad_role r) {
    return r == FOLD_ABJAD_CONSONANT || r == FOLD_ABJAD_AIN || r == FOLD_ABJAD_HAMZA || r == FOLD_ABJAD_HE ||
           r == FOLD_ABJAD_SHIN;
}

static void put_doubled(fold_str_view s, bool doubled, uint32_t src, fold_out *out) {
    if (doubled && s.len > 0) {
        fold_internal_out_put_bytes(out, s.data, 1, src);
    }
    fold_internal_out_put_bytes(out, s.data, s.len, src);
}

static void emit_marbuta(const fold_tables *t, const abjad_letter *l, const abjad_letter *prev, uint32_t style,
                         fold_out *out) {
    fold_str ending = fold_internal_abjad_const(t, ABJAD_CONST_ARABIC_MARBUTA + style);
    fold_str_view value = fold_pool_view(t, ending);
    bool has_fatha = prev != NULL && prev->vowel_len == 1 && prev->vowel[0] == 'a';
    size_t skip = has_fatha && value.len > 0 && value.data[0] == 'a' ? 1u : 0u;
    if (value.len > skip) {
        fold_internal_out_put_bytes(out, value.data + skip, value.len - skip, l->src);
    }
}

static void emit_arabic_letters(const fold_tables *t, const abjad_letter *w, size_t count, int style, bool persian,
                                fold_out *out) {
    size_t start = out->len;
    uint32_t s = (uint32_t)(style - 1);
    size_t first = 0;
    if (count > 2 && w[0].cp == 0x0627u && w[1].cp == 0x0644u) {
        fold_internal_out_put_str(out, t, fold_internal_abjad_const(t, ABJAD_CONST_ARABIC_ARTICLE + s), w[0].src);
        first = 2;
    }
    for (size_t k = first; k < count; ++k) {
        const abjad_letter *l = &w[k];
        const abjad_letter *next = k + 1 < count ? &w[k + 1] : NULL;
        bool at_start = k == first;
        bool before_u = k > first && w[k - 1].vowel_len == 1 && w[k - 1].vowel[0] == 'u';
        bool before_i = k > first && w[k - 1].vowel_len == 1 && w[k - 1].vowel[0] == 'i';
        bool lengthens = l->vowel_len == 0 && !l->shadda && !l->sukun &&
                         ((l->ch.role == FOLD_ABJAD_WAW && before_u) || (l->ch.role == FOLD_ABJAD_YEH && before_i));
        if (lengthens) {
            continue;
        }
        switch ((fold_abjad_role)l->ch.role) {
        case FOLD_ABJAD_CONSONANT:
        case FOLD_ABJAD_AIN: {
            fold_str_view val = fold_pool_view(t, l->ch.value[s]);
            fold_str spelling = 0;
            if (persian && style >= 2 &&
                fold_internal_rule_spelling(t, FOLD_SPELLING_ABJAD_PERSIAN, l->cp, &spelling)) {
                val = fold_pool_view(t, spelling);
            }
            put_doubled(val, l->shadda, l->src, out);
            if (l->vowel_len > 0) {
                fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            } else if (style >= 2 && at_start && !l->sukun && next != NULL &&
                       is_consonant_role((fold_abjad_role)next->ch.role)) {
                fold_internal_out_put_cp(out, 'a', l->src);
            }
            break;
        }
        case FOLD_ABJAD_ALEF:
            if (l->vowel_len > 0) {
                fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            } else if (at_start || !ends_with_vowel(out, start)) {
                fold_internal_out_put_str(out, t, l->ch.value[s], l->src);
            }
            break;
        case FOLD_ABJAD_WAW:
            if (l->vowel_len > 0 || at_start || ends_with_vowel(out, start) ||
                (next != NULL && next->ch.role == FOLD_ABJAD_ALEF)) {
                bool persian_v = persian && style == 3 && l->cp == 0x0648u;
                fold_str_view wv = {.data = persian_v ? "v" : "w", .len = 1};
                put_doubled(wv, l->shadda, l->src, out);
                fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            } else {
                fold_internal_out_put_str(out, t, fold_internal_abjad_const(t, ABJAD_CONST_ARABIC_WAW + s), l->src);
            }
            break;
        case FOLD_ABJAD_YEH:
            if (l->vowel_len > 0 || at_start || ends_with_vowel(out, start) ||
                (next != NULL && next->ch.role == FOLD_ABJAD_ALEF)) {
                fold_str_view yv = {.data = "y", .len = 1};
                put_doubled(yv, l->shadda, l->src, out);
                fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            } else {
                uint32_t idx = next != NULL ? (ABJAD_CONST_ARABIC_YEH + s) : ABJAD_CONST_ARABIC_YEH;
                fold_internal_out_put_str(out, t, fold_internal_abjad_const(t, idx), l->src);
            }
            break;
        case FOLD_ABJAD_MAKSURA:
            fold_internal_out_put_cp(out, 'a', l->src);
            break;
        case FOLD_ABJAD_MARBUTA:
            if (next != NULL) {
                fold_internal_out_put_cp(out, 't', l->src);
            } else {
                emit_marbuta(t, l, k > first ? l - 1 : NULL, s, out);
            }
            break;
        case FOLD_ABJAD_HAMZA:
            fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            break;
        case FOLD_ABJAD_VOWEL_LETTER:
            fold_internal_out_put_str(out, t, l->ch.value[s], l->src);
            break;
        case FOLD_ABJAD_NONE:
        case FOLD_ABJAD_HE:
        case FOLD_ABJAD_SHIN:
        case FOLD_ABJAD_VOWEL:
        case FOLD_ABJAD_SHADDA:
        case FOLD_ABJAD_SUKUN:
        case FOLD_ABJAD_DAGESH:
        case FOLD_ABJAD_SHIN_DOT:
        case FOLD_ABJAD_SIN_DOT:
        case FOLD_ABJAD_RAFE:
        case FOLD_ABJAD_GERESH:
        case FOLD_ABJAD_SHEVA:
            break;
        }
    }
}

/* Exact letters can distinguish words which share a primary key. Pointing takes precedence over both lookups. */
static bool find_abjad_word(const fold_tables *t, const fold_unit *u, size_t n, bool exact, fold_word *word) {
    char key[ABJAD_KEY_CAP];
    size_t len = 0;
    bool changed = false;
    for (size_t k = 0; k < n; ++k) {
        fold_abjad_char c;
        if (exact && fold_internal_abjad_char(t, u[k].cp, &c) && is_abjad_mark((fold_abjad_role)c.role)) {
            return false;
        }
        fold_kind kind = fold_kind_of(u[k].entry);
        if (kind == FOLD_KIND_DROP) {
            continue;
        }
        uint32_t cp = u[k].cp;
        if (kind == FOLD_KIND_CHAR) {
            changed = true;
            if (!exact) {
                cp = fold_payload_of(u[k].entry);
            }
        }
        if (len > sizeof key - 4) {
            return false;
        }
        len += fold_internal_encode_utf8(cp, key + len);
    }
    if (len == 0) {
        return false;
    }
    if (fold_internal_find_word(t, &t->abjad_words, key, len, word)) {
        return true;
    }
    return exact && changed && find_abjad_word(t, u, n, false, word);
}

static bool try_abjad_word(const fold_tables *t, const fold_unit *u, size_t n, int style, bool exact, fold_out *out) {
    fold_word word;
    if (style < 2 || t->abjad_words.count == 0u || !find_abjad_word(t, u, n, exact, &word)) {
        return false;
    }
    fold_str chosen = style == 2 ? word.value : ((word.alternate & 0xFFu) != 0u ? word.alternate : word.value);
    fold_str_view reading = fold_pool_view(t, chosen);
    if (reading.len == 0u) {
        return false;
    }
    for (size_t r = 0; r < reading.len; ++r) {
        size_t idx = (size_t)(((uint64_t)(2u * r + 1u) * (uint64_t)n) / (uint64_t)(2u * reading.len));
        fold_internal_out_put_bytes(out, reading.data + r, 1, u[idx].src);
    }
    return true;
}

static fold_rule_sequence word_patterns(const fold_tables *t, const abjad_letter *w, size_t n, bool hebrew) {
    if (hebrew) {
        return FOLD_SEQUENCE_ABJAD_HEBREW_PATTERNS;
    }
    bool persian = false;
    for (size_t i = 0; i < n; ++i) {
        if (fold_internal_rule_has(t, FOLD_SET_ABJAD_URDU_LETTERS, w[i].cp)) {
            return FOLD_SEQUENCE_ABJAD_URDU_PATTERNS;
        }
        persian = persian || fold_internal_rule_has(t, FOLD_SET_ABJAD_PERSIAN_LETTERS, w[i].cp);
    }
    return persian ? FOLD_SEQUENCE_ABJAD_PERSIAN_PATTERNS : FOLD_SEQUENCE_ABJAD_ARABIC_PATTERNS;
}

static bool match_shape(bool hebrew, fold_str_view row, const abjad_letter *w, size_t n, bool common,
                        fold_str_view *result) {
    size_t pos = 1;
    for (size_t i = 0; i < n; ++i) {
        if (pos >= row.len) {
            return false;
        }
        if (row.data[pos] == 'C') {
            uint32_t role = w[i].ch.role;
            if (role != FOLD_ABJAD_CONSONANT && role != FOLD_ABJAD_SHIN && !(role == FOLD_ABJAD_AIN && !hebrew)) {
                return false;
            }
            ++pos;
        } else {
            uint32_t cp;
            pos += fold_internal_decode_utf8(row.data, row.len, pos, &cp);
            if (cp != w[i].cp) {
                return false;
            }
        }
    }
    if (pos >= row.len || row.data[pos++] != '=') {
        return false;
    }
    size_t start = pos;
    while (pos < row.len && row.data[pos] != '/') {
        ++pos;
    }
    if (common && pos < row.len) {
        start = pos + 1;
        pos = row.len;
    }
    *result = (fold_str_view){.data = row.data + start, .len = pos - start};
    return result->len != 0;
}

static void spell_pattern(const fold_tables *t, const abjad_letter *w, size_t n, fold_rule_sequence group,
                          fold_str_view reading, fold_out *out) {
    size_t k = 0;
    for (size_t i = 0; i < reading.len; ++i) {
        char c = reading.data[i];
        if (c >= '1' && c <= '9' && (size_t)(c - '1') < n) {
            k = (size_t)(c - '1');
            const abjad_letter *l = w + k;
            fold_str spelling = l->ch.value[1];
            if (group == FOLD_SEQUENCE_ABJAD_HEBREW_PATTERNS && k > 0 && (l->ch.soft & 0xffu) != 0) {
                spelling = l->ch.soft;
            } else if (group == FOLD_SEQUENCE_ABJAD_PERSIAN_PATTERNS || group == FOLD_SEQUENCE_ABJAD_URDU_PATTERNS) {
                fold_str regional;
                if (fold_internal_rule_spelling(t, FOLD_SPELLING_ABJAD_PERSIAN, l->cp, &regional)) {
                    spelling = regional;
                }
            }
            fold_internal_out_put_str(out, t, spelling, l->src);
        } else {
            fold_internal_out_put_bytes(out, reading.data + i, 1, w[k].src);
        }
    }
}

/* The generator groups shapes by length, most specific first within each source group. */
static bool pattern_in(const fold_tables *t, const abjad_letter *w, size_t n, int style, fold_rule_sequence group,
                       fold_rule_sequence language, fold_out *out) {
    uint32_t lo = 0;
    uint32_t count = fold_internal_rule_count(t, group);
    uint32_t hi = count;
    char length = (char)('0' + n);
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        fold_str_view row = fold_internal_rule_sequence(t, group, mid);
        if (!row.len || row.data[0] < length) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (; lo < count; ++lo) {
        fold_str_view row = fold_internal_rule_sequence(t, group, lo);
        if (!row.len || row.data[0] != length) {
            break;
        }
        fold_str_view spelling;
        if (match_shape(language == FOLD_SEQUENCE_ABJAD_HEBREW_PATTERNS, row, w, n, style == 3, &spelling)) {
            spell_pattern(t, w, n, language, spelling, out);
            return true;
        }
    }
    return false;
}

static bool try_pattern(const fold_tables *t, const abjad_letter *w, size_t n, int style, bool hebrew, fold_out *out) {
    if (style < 2 || n < 2 || n > 9 || (!hebrew && w[0].cp == 0x0627u && w[1].cp == 0x0644u)) {
        return false;
    }
    fold_rule_sequence group = word_patterns(t, w, n, hebrew);
    return pattern_in(t, w, n, style, group, group, out) ||
           (!hebrew && pattern_in(t, w, n, style, FOLD_SEQUENCE_ABJAD_SHARED_PATTERNS, group, out));
}

void fold_internal_arabic(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    if (try_abjad_word(ctx->tables, u, n, style, true, out)) {
        return;
    }
    abjad_letter stack_buf[ABJAD_STACK_CAP];
    size_t alloc_bytes = 0;
    abjad_letter *w = alloc_letters(ctx, n, stack_buf, &alloc_bytes, out);
    if (w == NULL) {
        return;
    }
    bool pointed = false;
    size_t count = collect_abjad_letters(ctx->tables, u, n, w, &pointed);
    bool persian = (ctx->mask & fold_mask_of(FOLD_SCRIPT_ARABIC_FA)) != 0u;
    if (count != n || !try_pattern(ctx->tables, w, count, style, false, out)) {
        emit_arabic_letters(ctx->tables, w, count, style, persian, out);
    }
    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, w, alloc_bytes, alignof(abjad_letter));
    }
}

static void emit_hebrew_waw(const abjad_letter *l, const abjad_letter *next, fold_str_view vowel, bool at_start,
                            size_t start, size_t *io_k, fold_out *out) {
    if (l->dagesh && vowel.len == 0 && !at_start) {
        fold_internal_out_put_cp(out, 'u', l->src);
    } else if (vowel.len == 1 && vowel.data[0] == 'o' && !at_start) {
        fold_internal_out_put_cp(out, 'o', l->src);
    } else if (vowel.len > 0) {
        fold_internal_out_put_cp(out, 'v', l->src);
        fold_internal_out_put_bytes(out, vowel.data, vowel.len, l->src);
    } else if (next != NULL && next->ch.role == FOLD_ABJAD_WAW) {
        fold_internal_out_put_cp(out, 'v', l->src);
        ++(*io_k);
    } else if (at_start || ends_with_vowel(out, start)) {
        fold_internal_out_put_cp(out, 'v', l->src);
    } else {
        fold_internal_out_put_cp(out, 'o', l->src);
    }
}

static void emit_hebrew_yeh(const abjad_letter *l, const abjad_letter *next, fold_str_view vowel, bool at_start,
                            size_t start, int style, size_t *io_k, fold_out *out) {
    if (vowel.len > 0) {
        fold_internal_out_put_cp(out, 'y', l->src);
        fold_internal_out_put_bytes(out, vowel.data, vowel.len, l->src);
    } else if (next != NULL && next->ch.role == FOLD_ABJAD_YEH) {
        if (next->vowel_len == 0) {
            if (at_start || ends_with_vowel(out, start)) {
                fold_internal_out_put_cp(out, 'y', l->src);
            } else {
                fold_internal_out_put_bytes(out, style == 1 ? "ay" : "ai", 2, l->src);
            }
            ++(*io_k);
        } else if (at_start || ends_with_vowel(out, start)) {
            fold_internal_out_put_cp(out, 'y', l->src);
            fold_internal_out_put_bytes(out, next->vowel, next->vowel_len, next->src);
            ++(*io_k);
        } else {
            fold_internal_out_put_cp(out, 'i', l->src);
        }
    } else if (at_start || ends_with_vowel(out, start)) {
        if (!(ends_with_vowel(out, start) && fold_internal_out_last_ascii(out) == 'i')) {
            fold_internal_out_put_cp(out, 'y', l->src);
        }
    } else {
        fold_internal_out_put_cp(out, 'i', l->src);
    }
}

static void emit_hebrew_letters(const fold_tables *t, const abjad_letter *w, size_t count, bool pointed, int style,
                                fold_out *out) {
    size_t start = out->len;
    uint32_t s = (uint32_t)(style - 1);
    for (size_t k = 0; k < count; ++k) {
        const abjad_letter *l = &w[k];
        const abjad_letter *next = k + 1 < count ? &w[k + 1] : NULL;
        bool at_start = k == 0;
        fold_str_view vowel = {
            .data = l->sheva ? (at_start ? "e" : "") : l->vowel,
            .len = l->sheva ? (at_start ? 1u : 0u) : l->vowel_len,
        };
        bool guess_a =
            !pointed && style == 2 && at_start && next != NULL && is_consonant_role((fold_abjad_role)next->ch.role);
        switch ((fold_abjad_role)l->ch.role) {
        case FOLD_ABJAD_CONSONANT:
        case FOLD_ABJAD_SHIN: {
            fold_str_view spelled = fold_pool_view(t, l->ch.value[s]);
            if (l->ch.role == FOLD_ABJAD_SHIN && l->sin_dot) {
                spelled = (fold_str_view){.data = "s", .len = 1};
            }
            if (l->geresh && (l->ch.geresh & 0xFFu) != 0u) {
                spelled = fold_pool_view(t, l->ch.geresh);
            } else if ((l->ch.soft & 0xFFu) != 0u && !at_start && !l->dagesh && (pointed || style == 1)) {
                spelled = fold_pool_view(t, l->ch.soft);
            }
            fold_internal_out_put_bytes(out, spelled.data, spelled.len, l->src);
            if (vowel.len > 0) {
                fold_internal_out_put_bytes(out, vowel.data, vowel.len, l->src);
            } else if (guess_a) {
                fold_internal_out_put_cp(out, 'a', l->src);
            }
            break;
        }
        case FOLD_ABJAD_ALEF:
        case FOLD_ABJAD_AIN:
            if (vowel.len > 0) {
                fold_internal_out_put_bytes(out, vowel.data, vowel.len, l->src);
            } else if (!pointed && (next == NULL || at_start)) {
                fold_internal_out_put_cp(out, 'a', l->src);
            }
            break;
        case FOLD_ABJAD_WAW:
            emit_hebrew_waw(l, next, vowel, at_start, start, &k, out);
            break;
        case FOLD_ABJAD_YEH:
            emit_hebrew_yeh(l, next, vowel, at_start, start, style, &k, out);
            break;
        case FOLD_ABJAD_HE:
            if (next == NULL && !l->dagesh && vowel.len == 0) {
                if (!ends_with_vowel(out, start)) {
                    fold_internal_out_put_str(out, t, fold_internal_abjad_const(t, ABJAD_CONST_HEBREW_FINAL_HE + s),
                                              l->src);
                } else if (style == 2) {
                    fold_internal_out_put_cp(out, 'h', l->src);
                }
            } else {
                fold_internal_out_put_cp(out, 'h', l->src);
                if (vowel.len > 0) {
                    fold_internal_out_put_bytes(out, vowel.data, vowel.len, l->src);
                } else if (guess_a) {
                    fold_internal_out_put_cp(out, 'a', l->src);
                }
            }
            break;
        case FOLD_ABJAD_NONE:
        case FOLD_ABJAD_MAKSURA:
        case FOLD_ABJAD_MARBUTA:
        case FOLD_ABJAD_HAMZA:
        case FOLD_ABJAD_VOWEL_LETTER:
        case FOLD_ABJAD_VOWEL:
        case FOLD_ABJAD_SHADDA:
        case FOLD_ABJAD_SUKUN:
        case FOLD_ABJAD_DAGESH:
        case FOLD_ABJAD_SHIN_DOT:
        case FOLD_ABJAD_SIN_DOT:
        case FOLD_ABJAD_RAFE:
        case FOLD_ABJAD_GERESH:
        case FOLD_ABJAD_SHEVA:
            break;
        }
    }
}

void fold_internal_hebrew(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    abjad_letter stack_buf[ABJAD_STACK_CAP];
    size_t alloc_bytes = 0;
    abjad_letter *w = alloc_letters(ctx, n, stack_buf, &alloc_bytes, out);
    if (w == NULL) {
        return;
    }
    bool pointed = false;
    size_t count = collect_abjad_letters(ctx->tables, u, n, w, &pointed);
    if (count != n || (!try_abjad_word(ctx->tables, u, n, style, false, out) &&
                       !try_pattern(ctx->tables, w, count, style, true, out))) {
        emit_hebrew_letters(ctx->tables, w, count, pointed, style, out);
    }
    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, w, alloc_bytes, alignof(abjad_letter));
    }
}

void fold_internal_syriac(const fold_ctx *ctx, const fold_unit *u, size_t n, fold_out *out) {
    abjad_letter stack_buf[ABJAD_STACK_CAP];
    size_t alloc_bytes = 0;
    abjad_letter *w = alloc_letters(ctx, n, stack_buf, &alloc_bytes, out);
    if (w == NULL) {
        return;
    }
    bool pointed = false;
    size_t count = collect_abjad_letters(ctx->tables, u, n, w, &pointed);
    size_t start = out->len;
    for (size_t k = 0; k < count; ++k) {
        const abjad_letter *l = &w[k];
        bool at_start = k == 0;
        switch ((fold_abjad_role)l->ch.role) {
        case FOLD_ABJAD_CONSONANT:
            fold_internal_out_put_str(out, ctx->tables, l->ch.value[0], l->src);
            fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            break;
        case FOLD_ABJAD_ALEF:
        case FOLD_ABJAD_AIN:
            if (l->vowel_len > 0) {
                fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            } else if (at_start || k + 1 == count) {
                fold_internal_out_put_cp(out, 'a', l->src);
            }
            break;
        case FOLD_ABJAD_WAW:
        case FOLD_ABJAD_YEH: {
            bool consonant = l->vowel_len > 0 || at_start || ends_with_vowel(out, start);
            uint32_t cp =
                consonant ? (l->ch.role == FOLD_ABJAD_WAW ? 'w' : 'y') : (l->ch.role == FOLD_ABJAD_WAW ? 'u' : 'i');
            fold_internal_out_put_cp(out, cp, l->src);
            fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
            break;
        }
        case FOLD_ABJAD_NONE:
        case FOLD_ABJAD_MAKSURA:
        case FOLD_ABJAD_MARBUTA:
        case FOLD_ABJAD_HAMZA:
        case FOLD_ABJAD_VOWEL_LETTER:
        case FOLD_ABJAD_HE:
        case FOLD_ABJAD_SHIN:
        case FOLD_ABJAD_VOWEL:
        case FOLD_ABJAD_SHADDA:
        case FOLD_ABJAD_SUKUN:
        case FOLD_ABJAD_DAGESH:
        case FOLD_ABJAD_SHIN_DOT:
        case FOLD_ABJAD_SIN_DOT:
        case FOLD_ABJAD_RAFE:
        case FOLD_ABJAD_GERESH:
        case FOLD_ABJAD_SHEVA:
            break;
        }
    }
    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, w, alloc_bytes, alignof(abjad_letter));
    }
}

static bool emit_thaana_sukun(const fold_tables *t, const abjad_letter *l, const abjad_letter *next, fold_out *out) {
    fold_str spelling;
    if (fold_internal_rule_spelling(t, FOLD_SPELLING_ABJAD_THAANA_SUKUN, l->cp, &spelling)) {
        fold_internal_out_put_str(out, t, spelling, l->src);
        return true;
    }
    if (!fold_internal_rule_has(t, FOLD_SET_ABJAD_THAANA_GEMINATION, l->cp)) {
        return false;
    }
    fold_str_view following = next != NULL ? fold_pool_view(t, next->ch.value[0]) : (fold_str_view){0};
    if (following.len == 1) {
        fold_internal_out_put_bytes(out, following.data, 1, l->src);
    } else {
        fold_internal_out_put_cp(out, 'h', l->src);
    }
    return true;
}

void fold_internal_thaana(const fold_ctx *ctx, const fold_unit *u, size_t n, fold_out *out) {
    abjad_letter stack_buf[ABJAD_STACK_CAP];
    size_t alloc_bytes = 0;
    abjad_letter *w = alloc_letters(ctx, n, stack_buf, &alloc_bytes, out);
    if (w == NULL) {
        return;
    }
    bool pointed = false;
    size_t count = collect_abjad_letters(ctx->tables, u, n, w, &pointed);
    for (size_t k = 0; k < count; ++k) {
        const abjad_letter *l = &w[k];
        if (l->sukun && l->vowel_len == 0 && emit_thaana_sukun(ctx->tables, l, k + 1 < count ? l + 1 : NULL, out)) {
            continue;
        }
        if (l->ch.role == FOLD_ABJAD_CONSONANT) {
            fold_internal_out_put_str(out, ctx->tables, l->ch.value[0], l->src);
        }
        fold_internal_out_put_bytes(out, l->vowel, l->vowel_len, l->src);
    }
    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, w, alloc_bytes, alignof(abjad_letter));
    }
}
