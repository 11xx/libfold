#include "fold_internal.h"

enum {
    TIBETAN_STACK_CAP = 64,
    TIBETAN_FIRST = 0x0F00,
    TIBETAN_LAST = 0x0FFF,
    TIBETAN_BA = 0x0F56,
    TIBETAN_ACHUNG = 0x0F60,
};

typedef struct tibetan_stack {
    uint32_t base;
    bool subjoined;
    bool non_medial_subjoined;
    uint32_t src;
    size_t letter_off;
    size_t letter_len;
    size_t vowel_off;
    size_t vowel_len;
} tibetan_stack;

typedef struct tibetan_syllable {
    tibetan_stack *stacks;
    size_t stack_len;
    fold_str *letters;
    size_t letter_len;
    fold_str *vowels;
    size_t vowel_len;
    fold_str *coda;
    size_t coda_len;
    uint32_t coda_src;
} tibetan_syllable;

static bool prefixes_root(const fold_tables *t, uint32_t prefix, uint32_t root) {
    return fold_internal_rule_pair(t, FOLD_PAIRS_TIBETAN_PREFIX_ROOTS, prefix, root);
}

static bool is_suffix_letter(const fold_tables *t, uint32_t cp) {
    return fold_internal_rule_has(t, FOLD_SET_TIBETAN_SUFFIXES, cp);
}

static bool reads_root_first(const fold_tables *t, const tibetan_stack stacks[3]) {
    char text[12];
    size_t len = 0;
    for (size_t i = 0; i < 3; ++i) {
        len += fold_internal_encode_utf8(stacks[i].base, text + len);
    }
    uint32_t count = fold_internal_rule_count(t, FOLD_SEQUENCE_TIBETAN_ROOT_FIRST);
    for (uint32_t i = 0; i < count; ++i) {
        fold_str_view word = fold_internal_rule_sequence(t, FOLD_SEQUENCE_TIBETAN_ROOT_FIRST, i);
        if (word.len == len && memcmp(word.data, text, len) == 0) {
            return true;
        }
    }
    return false;
}

static size_t root_of(const fold_tables *t, const tibetan_stack *stacks, size_t count, bool attached) {
    for (size_t k = 0; k < count; ++k) {
        if (stacks[k].vowel_len > 0) {
            return k;
        }
    }
    for (size_t k = 0; k < count; ++k) {
        if (stacks[k].subjoined) {
            return k;
        }
    }
    if (count >= 4) {
        return 1;
    }
    if (count == 3) {
        bool prefixed = !stacks[0].subjoined && prefixes_root(t, stacks[0].base, stacks[1].base) &&
                        is_suffix_letter(t, stacks[2].base);
        return prefixed && !reads_root_first(t, stacks) ? 1u : 0u;
    }
    if (count == 2 && (attached || !is_suffix_letter(t, stacks[1].base)) &&
        prefixes_root(t, stacks[0].base, stacks[1].base)) {
        return 1;
    }
    return 0;
}

static bool is_valid_silent_prefix(const fold_tables *t, const tibetan_stack *s, const tibetan_stack *root_stack) {
    if (s->subjoined) {
        return false;
    }
    if (root_stack->non_medial_subjoined) {
        return s->base == TIBETAN_BA && fold_internal_rule_has(t, FOLD_SET_TIBETAN_SUPERSCRIPTS, root_stack->base);
    }
    return prefixes_root(t, s->base, root_stack->base);
}

/* A vowel on an attached particle belongs to that particle, independently of the stem vowel. */
static size_t particle_at(const fold_tables *t, const tibetan_stack *stacks, size_t n) {
    if (n >= 2 && stacks[n - 1].base == TIBETAN_ACHUNG && stacks[n - 1].vowel_len > 0) {
        return n - 1;
    }
    if (n >= 3 && stacks[n - 2].base == TIBETAN_ACHUNG &&
        fold_internal_rule_has(t, FOLD_SET_TIBETAN_PARTICLE_FINALS, stacks[n - 1].base)) {
        return n - 2;
    }
    return n;
}

/* Entries are sorted by their Wylie key, with '=' separating the key from its reading. */
static fold_str_view spoken_part(const fold_tables *t, fold_rule_sequence rule, const char *key, size_t len) {
    uint32_t lo = 0;
    uint32_t hi = fold_internal_rule_count(t, rule);
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        fold_str_view entry = fold_internal_rule_sequence(t, rule, mid);
        /* The separator sorts before every lower-case letter, including in a key with a longer prefix. */
        int cmp = memcmp(key, entry.data, len < entry.len ? len : entry.len);
        if (cmp == 0 && len < entry.len && entry.data[len] == '=') {
            return (fold_str_view){.data = entry.data + len + 1, .len = entry.len - len - 1};
        }
        if (cmp < 0 || (cmp == 0 && len < entry.len)) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return (fold_str_view){0};
}

static void speak_syllable(const fold_tables *t, const tibetan_syllable *syl, fold_out_mark mark, bool after_vowel,
                           fold_out *out) {
    if (out->status != FOLD_OK || out->len <= mark.text) {
        return;
    }
    const char *word = out->text + mark.text;
    size_t n = out->len - mark.text;
    fold_str weak = 0;
    bool simple = syl->stack_len == 1 && syl->letter_len == 1 && syl->vowel_len == 0;
    fold_str_view whole =
        after_vowel && simple &&
                fold_internal_rule_spelling(t, FOLD_SPELLING_TIBETAN_AFTER_VOWEL, syl->stacks[0].base, &weak)
            ? fold_pool_view(t, weak)
            : spoken_part(t, FOLD_SEQUENCE_TIBETAN_SPOKEN_SYLLABLES, word, n);
    if (whole.len > 0) {
        out->len = mark.text;
        out->idx_len = mark.index;
        fold_internal_out_put_bytes(out, whole.data, whole.len, syl->stacks[0].src);
        return;
    }
    size_t split = 0;
    while (split < n && memchr("aeiou", word[split], 5) == NULL) {
        ++split;
    }
    if (split == n) {
        return;
    }
    fold_str_view onset = spoken_part(t, FOLD_SEQUENCE_TIBETAN_SPOKEN_ONSETS, word, split);
    fold_str_view rhyme = spoken_part(t, FOLD_SEQUENCE_TIBETAN_SPOKEN_RHYMES, word + split, n - split);
    if (onset.len == 0 && rhyme.len == 0) {
        return;
    }
    /* Wylie is ASCII. Leave the rhyme and its source mapping together as the onset changes length. */
    if (out->with_index && out->idx_len - mark.index != n) {
        return;
    }
    if (onset.len > 0) {
        uint32_t src = syl->stacks[0].src;
        if (onset.len > split && !fold_internal_out_put_bytes(out, onset.data, onset.len - split, src)) {
            return;
        }
        char *text = out->text + mark.text;
        memmove(text + onset.len, text + split, n - split);
        memcpy(text, onset.data, onset.len);
        out->len = mark.text + onset.len + n - split;
        if (out->with_index) {
            uint32_t *index = out->src_index + mark.index;
            memmove(index + onset.len, index + split, (n - split) * sizeof *index);
            for (size_t k = 0; k < onset.len; ++k) {
                index[k] = src;
            }
            out->idx_len = mark.index + onset.len + n - split;
        }
    }
    if (rhyme.len > 0) {
        out->len -= n - split;
        if (out->with_index) {
            out->idx_len -= n - split;
        }
        uint32_t src = out->with_index ? out->src_index[out->idx_len] : syl->stacks[0].src;
        fold_internal_out_put_bytes(out, rhyme.data, rhyme.len, src);
    }
}

static void fold_syllable(const fold_tables *t, tibetan_syllable *syl, int style, bool token_spaces, size_t run_start,
                          fold_out *out) {
    if (syl->stack_len == 0) {
        return;
    }
    bool added_space = false;
    size_t space_text_pos = out->len;
    size_t space_idx_pos = out->idx_len;
    if (token_spaces && out->len > run_start && out->text[out->len - 1] != ' ') {
        added_space = true;
        fold_internal_out_put_cp(out, ' ', syl->stacks[0].src);
    }
    fold_out_mark start = fold_internal_out_mark(out);
    size_t particle = particle_at(t, syl->stacks, syl->stack_len);
    size_t root = root_of(t, syl->stacks, particle, particle < syl->stack_len);
    for (size_t k = 0; k < syl->stack_len; ++k) {
        const tibetan_stack *s = &syl->stacks[k];
        for (size_t i = 0; i < s->letter_len; ++i) {
            fold_str letter = syl->letters[s->letter_off + i];
            fold_str_view lv = fold_pool_view(t, letter);
            if (style >= 2 && lv.len == 1 && lv.data[0] == '\'') {
                continue;
            }
            fold_internal_out_put_str(out, t, letter, s->src);
        }
        if (k < root && (k + 1 < root || !is_valid_silent_prefix(t, s, &syl->stacks[root]))) {
            fold_internal_out_put_cp(out, 'a', s->src);
        }
        if (k != root && k != particle) {
            continue;
        }
        if (s->vowel_len == 0) {
            fold_internal_out_put_cp(out, 'a', s->src);
        }
        for (size_t i = 0; i < s->vowel_len; ++i) {
            fold_internal_out_put_str(out, t, syl->vowels[s->vowel_off + i], s->src);
        }
    }
    for (size_t i = 0; i < syl->coda_len; ++i) {
        fold_internal_out_put_str(out, t, syl->coda[i], syl->coda_src);
    }
    if (style == 3 && syl->coda_len == 0) {
        bool after_vowel = space_text_pos > run_start && memchr("aeiou", out->text[space_text_pos - 1], 5) != NULL;
        speak_syllable(t, syl, start, after_vowel, out);
        if (out->status == FOLD_OK && space_text_pos > run_start && out->len > start.text &&
            fold_internal_rule_pair(t, FOLD_PAIRS_TIBETAN_SPOKEN_DOUBLES, (unsigned char)out->text[space_text_pos - 1],
                                    (unsigned char)out->text[start.text])) {
            out->text[space_text_pos - 1] = out->text[start.text];
        }
    }
    if (added_space && out->len == space_text_pos + 1) {
        out->len = space_text_pos;
        if (out->with_index) {
            out->idx_len = space_idx_pos;
        }
    }
    syl->stack_len = 0;
    syl->letter_len = 0;
    syl->vowel_len = 0;
    syl->coda_len = 0;
}

static void tibetan_process(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, tibetan_syllable *syl,
                            fold_out *out) {
    const fold_tables *t = ctx->tables;
    size_t run_start = out->len;
    for (size_t k = 0; k < n; ++k) {
        fold_tibetan_char c = {
            .role = FOLD_TIBETAN_NONE,
            .roman = 0,
        };
        if (u[k].cp >= TIBETAN_FIRST && u[k].cp <= TIBETAN_LAST) {
            fold_internal_tibetan_char(t, u[k].cp - TIBETAN_FIRST, &c);
        }
        switch ((fold_tibetan_role)c.role) {
        case FOLD_TIBETAN_BASE:
            syl->stacks[syl->stack_len++] = (tibetan_stack){
                .base = u[k].cp,
                .subjoined = false,
                .non_medial_subjoined = false,
                .src = u[k].src,
                .letter_off = syl->letter_len,
                .letter_len = 1,
                .vowel_off = syl->vowel_len,
                .vowel_len = 0,
            };
            syl->letters[syl->letter_len++] = c.roman;
            break;
        case FOLD_TIBETAN_SUBJOINED:
            if (syl->stack_len == 0) {
                break;
            }
            syl->letters[syl->letter_len++] = c.roman;
            syl->stacks[syl->stack_len - 1].letter_len += 1;
            syl->stacks[syl->stack_len - 1].subjoined = true;
            if (!fold_internal_rule_has(t, FOLD_SET_TIBETAN_NATIVE_MEDIALS, u[k].cp)) {
                syl->stacks[syl->stack_len - 1].non_medial_subjoined = true;
            }
            break;
        case FOLD_TIBETAN_VOWEL:
            if (syl->stack_len > 0) {
                syl->vowels[syl->vowel_len++] = c.roman;
                syl->stacks[syl->stack_len - 1].vowel_len += 1;
            }
            break;
        case FOLD_TIBETAN_CODA:
            syl->coda[syl->coda_len++] = c.roman;
            syl->coda_src = u[k].src;
            break;
        case FOLD_TIBETAN_TSHEG:
            fold_syllable(t, syl, style, ctx->token_spaces, run_start, out);
            break;
        case FOLD_TIBETAN_NONE:
            break;
        }
    }
    fold_syllable(t, syl, style, ctx->token_spaces, run_start, out);
}

void fold_internal_tibetan(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    tibetan_stack stack_stacks[TIBETAN_STACK_CAP];
    fold_str stack_letters[TIBETAN_STACK_CAP];
    fold_str stack_vowels[TIBETAN_STACK_CAP];
    fold_str stack_coda[TIBETAN_STACK_CAP];

    tibetan_syllable syl = {
        .stacks = stack_stacks,
        .letters = stack_letters,
        .vowels = stack_vowels,
        .coda = stack_coda,
    };

    size_t stacks_bytes = 0;
    size_t strs_bytes = 0;
    if (n > TIBETAN_STACK_CAP) {
        if (n > SIZE_MAX / sizeof *syl.stacks || n > SIZE_MAX / (3u * sizeof(fold_str))) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        stacks_bytes = n * sizeof *syl.stacks;
        strs_bytes = n * 3u * sizeof(fold_str);
        syl.stacks = fold_internal_alloc(ctx->alloc, stacks_bytes, alignof(tibetan_stack));
        fold_str *strs = fold_internal_alloc(ctx->alloc, strs_bytes, alignof(fold_str));
        if (syl.stacks == NULL || strs == NULL) {
            if (syl.stacks != NULL) {
                fold_internal_free(ctx->alloc, syl.stacks, stacks_bytes, alignof(tibetan_stack));
            }
            if (strs != NULL) {
                fold_internal_free(ctx->alloc, strs, strs_bytes, alignof(fold_str));
            }
            out->status = FOLD_NO_MEMORY;
            return;
        }
        syl.letters = strs;
        syl.vowels = strs + n;
        syl.coda = strs + 2u * n;
    }

    tibetan_process(ctx, u, n, style, &syl, out);

    if (stacks_bytes > 0) {
        fold_internal_free(ctx->alloc, syl.stacks, stacks_bytes, alignof(tibetan_stack));
        fold_internal_free(ctx->alloc, syl.letters, strs_bytes, alignof(fold_str));
    }
}
