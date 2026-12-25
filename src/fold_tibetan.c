#include "fold_internal.h"

enum {
    TIBETAN_STACK_CAP = 64,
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

static bool is_native_medial(uint32_t cp) {
    return cp == 0x0FB1u || cp == 0x0FB2u || cp == 0x0FB3u || cp == 0x0FADu;
}

static bool is_superscript_base(uint32_t cp) {
    return cp == 0x0F62u || cp == 0x0F63u || cp == 0x0F66u;
}

static bool cp_in_list(uint32_t cp, const uint32_t *list, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (list[i] == cp) {
            return true;
        }
    }
    return false;
}

static bool prefixes_root(uint32_t prefix, uint32_t root) {
    static const uint32_t GA_ROOTS[] = {
        0x0F45u, 0x0F49u, 0x0F4Fu, 0x0F51u, 0x0F53u, 0x0F59u, 0x0F5Eu, 0x0F5Fu, 0x0F61u, 0x0F64u, 0x0F66u,
    };
    static const uint32_t DA_ROOTS[] = {
        0x0F40u, 0x0F42u, 0x0F44u, 0x0F54u, 0x0F56u, 0x0F58u,
    };
    static const uint32_t BA_ROOTS[] = {
        0x0F40u, 0x0F42u, 0x0F45u, 0x0F4Fu, 0x0F51u, 0x0F59u, 0x0F5Eu, 0x0F5Fu, 0x0F64u, 0x0F66u,
    };
    static const uint32_t MA_ROOTS[] = {
        0x0F41u, 0x0F42u, 0x0F44u, 0x0F46u, 0x0F47u, 0x0F49u, 0x0F50u, 0x0F51u, 0x0F53u, 0x0F5Au, 0x0F5Bu,
    };
    static const uint32_t AA_ROOTS[] = {
        0x0F41u, 0x0F42u, 0x0F46u, 0x0F47u, 0x0F50u, 0x0F51u, 0x0F55u, 0x0F56u, 0x0F5Au, 0x0F5Bu,
    };

    switch (prefix) {
    case 0x0F42u:
        return cp_in_list(root, GA_ROOTS, sizeof GA_ROOTS / sizeof *GA_ROOTS);
    case 0x0F51u:
        return cp_in_list(root, DA_ROOTS, sizeof DA_ROOTS / sizeof *DA_ROOTS);
    case 0x0F56u:
        return cp_in_list(root, BA_ROOTS, sizeof BA_ROOTS / sizeof *BA_ROOTS);
    case 0x0F58u:
        return cp_in_list(root, MA_ROOTS, sizeof MA_ROOTS / sizeof *MA_ROOTS);
    case 0x0F60u:
        return cp_in_list(root, AA_ROOTS, sizeof AA_ROOTS / sizeof *AA_ROOTS);
    default:
        return false;
    }
}

static bool is_suffix_letter(uint32_t cp) {
    switch (cp) {
    case 0x0F42u:
    case 0x0F44u:
    case 0x0F51u:
    case 0x0F53u:
    case 0x0F56u:
    case 0x0F58u:
    case 0x0F60u:
    case 0x0F62u:
    case 0x0F63u:
    case 0x0F66u:
        return true;
    default:
        return false;
    }
}

static bool reads_root_first(uint32_t first, uint32_t second, uint32_t third) {
    return third == 0x0F66u && ((first == 0x0F58u && second == 0x0F44u) || (first == 0x0F56u && second == 0x0F42u));
}

static size_t root_of(const tibetan_stack *stacks, size_t count) {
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
        bool prefixed =
            !stacks[0].subjoined && prefixes_root(stacks[0].base, stacks[1].base) && is_suffix_letter(stacks[2].base);
        return prefixed && !reads_root_first(stacks[0].base, stacks[1].base, stacks[2].base) ? 1u : 0u;
    }
    if (count == 2 && !is_suffix_letter(stacks[1].base) && prefixes_root(stacks[0].base, stacks[1].base)) {
        return 1;
    }
    return 0;
}

static bool is_valid_silent_prefix(const tibetan_stack *s, const tibetan_stack *root_stack) {
    if (s->subjoined) {
        return false;
    }
    if (root_stack->non_medial_subjoined) {
        return s->base == 0x0F56u && is_superscript_base(root_stack->base);
    }
    return prefixes_root(s->base, root_stack->base);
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
    size_t root = root_of(syl->stacks, syl->stack_len);
    for (size_t k = 0; k < syl->stack_len; ++k) {
        const tibetan_stack *s = &syl->stacks[k];
        for (size_t i = 0; i < s->letter_len; ++i) {
            fold_str letter = syl->letters[s->letter_off + i];
            fold_str_view lv = fold_pool_view(t, letter);
            if (style == 2 && lv.len == 1 && lv.data[0] == '\'') {
                continue;
            }
            fold_internal_out_put_str(out, t, letter, s->src);
        }
        if (k < root && (k + 1 < root || !is_valid_silent_prefix(s, &syl->stacks[root]))) {
            fold_internal_out_put_cp(out, 'a', s->src);
        }
        if (k != root) {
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
        if (u[k].cp >= 0x0F00u && u[k].cp <= 0x0FFFu) {
            fold_internal_tibetan_char(t, u[k].cp - 0x0F00u, &c);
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
            if (!is_native_medial(u[k].cp)) {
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
