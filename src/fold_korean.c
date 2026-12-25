#include "fold_internal.h"

typedef enum hangul_initial {
    INIT_G = 0,
    INIT_KK = 1,
    INIT_N = 2,
    INIT_D = 3,
    INIT_TT = 4,
    INIT_R = 5,
    INIT_M = 6,
    INIT_B = 7,
    INIT_PP = 8,
    INIT_S = 9,
    INIT_SS = 10,
    INIT_NULL = 11,
    INIT_J = 12,
    INIT_JJ = 13,
    INIT_CH = 14,
    INIT_K = 15,
    INIT_T = 16,
    INIT_P = 17,
    INIT_H = 18,
    INIT_LATERAL = 19,
} hangul_initial;

typedef enum hangul_coda {
    CODA_K = 0,
    CODA_N = 1,
    CODA_T = 2,
    CODA_L = 3,
    CODA_M = 4,
    CODA_P = 5,
    CODA_NG = 6,
    CODA_NONE = 7,
} hangul_coda;

enum {
    VOWEL_A = 0,
    VOWEL_YEO = 6,
    VOWEL_O = 8,
    VOWEL_YO = 12,
    VOWEL_I = 20,
    FINAL_NH = 6,
    FINAL_LH = 15,
    FINAL_NG = 21,
    FINAL_H = 27,
    HANGUL_STACK_CAP = 64,
};

typedef struct hangul_liaison {
    int kept;
    int carried;
} hangul_liaison;

typedef struct hangul_syllable {
    int initial;
    int vowel;
    int final_jamo;
    uint32_t src;
    bool archaic;
} hangul_syllable;

typedef struct hangul_boundary {
    hangul_coda coda;
    int onset;
} hangul_boundary;

static const hangul_coda FINAL_CODA[28] = {
    CODA_NONE, CODA_K, CODA_K, CODA_K, CODA_N, CODA_N, CODA_N, CODA_T,  CODA_L, CODA_K, CODA_M, CODA_L, CODA_L, CODA_L,
    CODA_P,    CODA_L, CODA_M, CODA_P, CODA_P, CODA_T, CODA_T, CODA_NG, CODA_T, CODA_T, CODA_K, CODA_T, CODA_P, CODA_T,
};

static const hangul_liaison LIAISON[28] = {
    {0, -1},     {0, INIT_G}, {0, INIT_KK}, {1, INIT_S}, {0, INIT_N},  {4, INIT_J}, {0, INIT_N},
    {0, INIT_D}, {0, INIT_R}, {8, INIT_G},  {8, INIT_M}, {8, INIT_B},  {8, INIT_S}, {8, INIT_T},
    {8, INIT_P}, {0, INIT_R}, {0, INIT_M},  {0, INIT_B}, {17, INIT_S}, {0, INIT_S}, {0, INIT_SS},
    {21, -1},    {0, INIT_J}, {0, INIT_CH}, {0, INIT_K}, {0, INIT_T},  {0, INIT_P}, {0, -1},
};

static const char *const ARCHAIC_INIT_11[77] = {
    "ng",  "nn",  "nd",  "nb",  "dg",  "rn",  "rr", "rh", "r",  "mb", "m",  "bg", "bn", "bd", "bs", "bsg",
    "bsd", "bsb", "bss", "bsj", "bj",  "bch", "bt", "bp", "v",  "vv", "sg", "sn", "sd", "sr", "sm", "sb",
    "sbg", "sss", "s",   "sj",  "sch", "sk",  "st", "sp", "sh", "s",  "ss", "s",  "ss", "z",  "g",  "d",
    "m",   "b",   "s",   "z",   "ng",  "j",   "ch", "t",  "p",  "ng", "j",  "j",  "jj", "j",  "jj", "chk",
    "chh", "ch",  "ch",  "pb",  "f",   "hh",  "'",  "gd", "ns", "nj", "nh", "dr", "",
};

static const char *const ARCHAIC_INIT_A9[29] = {
    "dm", "db", "ds", "dj",  "rg", "rkk", "rd",  "rtt", "rm", "rb",  "rpp", "rv", "rs", "rj", "rk",
    "mg", "md", "ms", "bst", "bk", "bh",  "ssb", "r",   "h",  "jjh", "tt",  "ph", "hs", "'",
};

static const char *const ARCHAIC_VOWEL_11[50] = {
    "ao",  "au",    "yao",   "yayo",  "eoo", "eou", "eoeu", "yeoo", "yeou",  "oeo", "oe",   "oye", "oo",
    "ou",  "yoya",  "yoyae", "yoyeo", "yoo", "yoi", "ua",   "uae",  "ueoeu", "uye", "uu",   "yua", "yueo",
    "yue", "yuyeo", "yuye",  "yuu",   "yui", "euu", "eueu", "uiu",  "ia",    "iya", "io",   "iu",  "ieu",
    "io",  "o",     "oeo",   "ou",    "oi",  "yo",  "aeu",  "yau",  "yeoya", "oya", "oyae",
};

static const char *const ARCHAIC_VOWEL_D7[23] = {
    "oyeo", "ooi",  "yoa",  "yoae", "yoeo", "uyeo", "uii", "yuae", "yuo", "eua", "eueo", "eue",
    "euo",  "iyao", "iyae", "iyeo", "iye",  "ioi",  "iyo", "iyu",  "ii",  "oa",  "oe",
};

static const char *const ARCHAIC_FINAL_11[61] = {
    "kl",  "ksk", "nk", "nt",  "ns", "nz", "nt", "tk", "tl", "lks", "ln",  "lt",  "lth", "ll",  "lmk", "lms",
    "lps", "lph", "lv", "lss", "lz", "lk", "l'", "mk", "ml", "mp",  "ms",  "mss", "mz",  "mch", "mh",  "m",
    "pl",  "pp",  "ph", "v",   "sk", "st", "sl", "sp", "z",  "ngk", "ngk", "ng",  "ngk", "ng",  "ngs", "ngz",
    "pp",  "f",   "hn", "hl",  "hm", "hp", "'",  "kn", "kp", "kch", "kk",  "kh",  "nn",
};

static const char *const ARCHAIC_FINAL_D7[49] = {
    "nl",  "nch", "tt", "ttp", "tp", "ts",  "tsk", "tj", "tch", "tt",  "lk", "lkh", "llk", "lmh", "lpt", "lpp", "lng",
    "l'h", "l",   "mn", "mnn", "mm", "mps", "mj",  "pt", "plp", "pm",  "pp", "pst", "pj",  "pch", "sm",  "sv",  "ssk",
    "sst", "sz",  "sj", "sch", "st", "sh",  "zp",  "zv", "ngm", "ngh", "jp", "jpp", "jj",  "ps",  "pt",
};

static void put_cstr(fold_out *out, const char *s, uint32_t src) {
    size_t len = 0;
    while (s[len] != '\0') {
        ++len;
    }
    if (len > 0) {
        fold_internal_out_put_bytes(out, s, len, src);
    }
}

static bool is_archaic_init(uint32_t cp) {
    return (cp >= 0x1113u && cp <= 0x115Fu) || (cp >= 0xA960u && cp <= 0xA97Cu);
}

static bool is_archaic_vowel(uint32_t cp) {
    return cp == 0x1160u || (cp >= 0x1176u && cp <= 0x11A7u) || (cp >= 0xD7B0u && cp <= 0xD7C6u);
}

static bool is_archaic_final(uint32_t cp) {
    return (cp >= 0x11C3u && cp <= 0x11FFu) || (cp >= 0xD7CBu && cp <= 0xD7FBu);
}

static const char *archaic_init_str(uint32_t cp) {
    if (cp >= 0x1113u && cp <= 0x115Fu) {
        return ARCHAIC_INIT_11[cp - 0x1113u];
    }
    if (cp >= 0xA960u && cp <= 0xA97Cu) {
        return ARCHAIC_INIT_A9[cp - 0xA960u];
    }
    return NULL;
}

static const char *archaic_vowel_str(uint32_t cp, int style) {
    bool use_a = style == 1 || style == 2;
    if (cp == 0x1160u) {
        return "";
    }
    if (use_a) {
        switch (cp) {
        case 0x119Du:
            return "ia";
        case 0x119Eu:
            return "a";
        case 0x119Fu:
            return "aeo";
        case 0x11A0u:
            return "au";
        case 0x11A1u:
            return "ae";
        case 0xD7C5u:
            return "aa";
        case 0xD7C6u:
            return "ae";
        default:
            break;
        }
    }
    if (cp >= 0x1176u && cp <= 0x11A7u) {
        return ARCHAIC_VOWEL_11[cp - 0x1176u];
    }
    if (cp >= 0xD7B0u && cp <= 0xD7C6u) {
        return ARCHAIC_VOWEL_D7[cp - 0xD7B0u];
    }
    return NULL;
}

static const char *archaic_final_str(uint32_t cp) {
    if (cp >= 0x11C3u && cp <= 0x11FFu) {
        return ARCHAIC_FINAL_11[cp - 0x11C3u];
    }
    if (cp >= 0xD7CBu && cp <= 0xD7FBu) {
        return ARCHAIC_FINAL_D7[cp - 0xD7CBu];
    }
    return NULL;
}

static int aspirated(int initial) {
    switch (initial) {
    case INIT_G:
    case INIT_KK:
        return INIT_K;
    case INIT_D:
    case INIT_S:
    case INIT_SS:
        return INIT_T;
    case INIT_B:
        return INIT_P;
    case INIT_J:
        return INIT_CH;
    default:
        return initial;
    }
}

static hangul_coda nasalized(hangul_coda c) {
    switch (c) {
    case CODA_K:
        return CODA_NG;
    case CODA_T:
        return CODA_N;
    case CODA_P:
        return CODA_M;
    case CODA_N:
    case CODA_L:
    case CODA_M:
    case CODA_NG:
    case CODA_NONE:
        return c;
    }
    return c;
}

static bool is_obstruent(hangul_coda c) {
    return c == CODA_K || c == CODA_T || c == CODA_P;
}

static bool is_voiced_coda(hangul_coda c) {
    return c == CODA_NONE || c == CODA_N || c == CODA_L || c == CODA_M || c == CODA_NG;
}

static hangul_boundary written_boundary(int final_jamo, int initial) {
    return (hangul_boundary){
        .coda = FINAL_CODA[final_jamo],
        .onset = initial,
    };
}

static hangul_boundary spoken_boundary(int final_jamo, int initial, int vowel) {
    if (final_jamo == 0) {
        return (hangul_boundary){.coda = CODA_NONE, .onset = initial};
    }
    if (initial == INIT_NULL) {
        if (final_jamo == FINAL_NG) {
            return (hangul_boundary){.coda = CODA_NG, .onset = INIT_NULL};
        }
        hangul_liaison l = LIAISON[final_jamo];
        int onset = l.carried < 0 ? INIT_NULL : l.carried;
        bool palatal = vowel == VOWEL_I || vowel == VOWEL_YEO;
        if (palatal && onset == INIT_D) {
            onset = INIT_J;
        }
        if (palatal && onset == INIT_T) {
            onset = INIT_CH;
        }
        return (hangul_boundary){.coda = l.kept ? FINAL_CODA[l.kept] : CODA_NONE, .onset = onset};
    }
    hangul_coda c = FINAL_CODA[final_jamo];
    if (final_jamo == FINAL_NH || final_jamo == FINAL_LH || final_jamo == FINAL_H) {
        hangul_coda remaining = final_jamo == FINAL_NH ? CODA_N : (final_jamo == FINAL_LH ? CODA_L : CODA_NONE);
        if (initial == INIT_G || initial == INIT_D || initial == INIT_J) {
            return (hangul_boundary){.coda = remaining, .onset = aspirated(initial)};
        }
        if (final_jamo == FINAL_H) {
            if (initial == INIT_N) {
                return (hangul_boundary){.coda = CODA_N, .onset = INIT_N};
            }
            return (hangul_boundary){.coda = CODA_NONE, .onset = initial};
        }
        /* Remaining coda after ㅎ drops from ㄶ/ㅀ still assimilates normally. */
        c = remaining;
    }
    if (initial == INIT_H && is_obstruent(c)) {
        hangul_liaison l = LIAISON[final_jamo];
        int onset = aspirated(l.carried < 0 ? INIT_H : l.carried);
        if ((vowel == VOWEL_I || vowel == VOWEL_YEO) && onset == INIT_T) {
            onset = INIT_CH;
        }
        return (hangul_boundary){.coda = l.kept ? FINAL_CODA[l.kept] : CODA_NONE, .onset = onset};
    }
    if (c == CODA_L && initial == INIT_N) {
        return (hangul_boundary){.coda = CODA_L, .onset = INIT_LATERAL};
    }
    if (initial == INIT_N || initial == INIT_M) {
        return (hangul_boundary){.coda = is_obstruent(c) ? nasalized(c) : c, .onset = initial};
    }
    if (initial == INIT_R) {
        if (c == CODA_L || c == CODA_N) {
            return (hangul_boundary){.coda = CODA_L, .onset = INIT_LATERAL};
        }
        return (hangul_boundary){.coda = nasalized(c), .onset = INIT_N};
    }
    return (hangul_boundary){.coda = c, .onset = initial};
}

static void put_initial(const fold_tables *t, const fold_hangul_style *st, int onset, bool voiced, uint32_t src,
                        fold_out *out) {
    if (onset == INIT_LATERAL) {
        fold_internal_out_put_str(out, t, st->lateral, src);
        return;
    }
    fold_internal_out_put_str(out, t, voiced ? st->voiced_initial[onset] : st->initial[onset], src);
}

static uint32_t syllable_cp(const hangul_syllable *s) {
    return 0xAC00u + (uint32_t)((s->initial * 21 + s->vowel) * 28 + s->final_jamo);
}

static void fold_hangul_word(const fold_ctx *ctx, const hangul_syllable *syl, size_t n, int style, fold_out *out);

static void fold_hangul_name(const fold_ctx *ctx, const hangul_syllable *syl, size_t n, fold_out *out) {
    const fold_tables *t = ctx->tables;
    char key[8];
    size_t len1 = fold_internal_encode_utf8(syllable_cp(&syl[0]), key);
    size_t len2 = n > 1 ? len1 + fold_internal_encode_utf8(syllable_cp(&syl[1]), key + len1) : len1;

    fold_hangul_surname surname;
    size_t next = 0;
    if (n > 1 && !syl[0].archaic && !syl[1].archaic && fold_internal_hangul_surname(t, key, len2, &surname)) {
        fold_internal_out_put_str(out, t, surname.syllables[0], syl[0].src);
        fold_internal_out_put_str(out, t, surname.syllables[1], syl[1].src);
        next = 2;
    } else if (!syl[0].archaic && fold_internal_hangul_surname(t, key, len1, &surname)) {
        fold_internal_out_put_str(out, t, surname.syllables[0], syl[0].src);
        next = 1;
    }

    for (; next < n; ++next) {
        char gkey[4];
        size_t glen = fold_internal_encode_utf8(syllable_cp(&syl[next]), gkey);
        fold_word given;
        if (!syl[next].archaic && fold_internal_find_word(t, &t->hangul_given, gkey, glen, &given)) {
            fold_internal_out_put_str(out, t, given.value, syl[next].src);
        } else {
            fold_hangul_word(ctx, &syl[next], 1, 0, out);
        }
    }
}

static void fold_hangul_word(const fold_ctx *ctx, const hangul_syllable *syl, size_t n, int style, fold_out *out) {
    if (style == 3) {
        fold_hangul_name(ctx, syl, n, out);
        return;
    }
    const fold_tables *t = ctx->tables;
    fold_hangul_style st;
    fold_internal_hangul_style(t, style == 2 ? 1u : 0u, &st);

    int onset = syl[0].initial;
    bool voiced = false;
    for (size_t k = 0; k < n; ++k) {
        const hangul_syllable *s = &syl[k];
        put_initial(t, &st, onset, voiced, s->src, out);
        fold_internal_out_put_str(out, t, st.vowel[s->vowel], s->src);
        hangul_boundary b = {
            .coda = FINAL_CODA[s->final_jamo],
            .onset = 0,
        };
        if (k + 1 < n) {
            b = style == 0 ? written_boundary(s->final_jamo, syl[k + 1].initial)
                           : spoken_boundary(s->final_jamo, syl[k + 1].initial, syl[k + 1].vowel);
            onset = b.onset;
            voiced = is_voiced_coda(b.coda);
        }
        if (b.coda != CODA_NONE) {
            fold_internal_out_put_str(out, t, st.coda[b.coda], s->src);
        }
    }
}

/* Runs also hold marks and decomposed scalars of other scripts, whose payloads are not jamo. */
static int jamo_kind(const fold_unit *u) {
    uint32_t p = fold_payload_of(u->entry);
    bool is_jamo = fold_kind_of(u->entry) == FOLD_KIND_SCRIPT && fold_script_of(u->entry) == FOLD_SCRIPT_HANGUL;
    if (!is_jamo || p == 0u || p == FOLD_JAMO_ARCHAIC) {
        return -1;
    }
    return (int)((p - 1u) / FOLD_JAMO_KIND_STRIDE);
}

static int jamo_index(const fold_unit *u) {
    return (int)((fold_payload_of(u->entry) - 1u) % FOLD_JAMO_KIND_STRIDE);
}

static int modern_vowel_for(const fold_unit *u, int style) {
    if (jamo_kind(u) == 1) {
        return jamo_index(u);
    }
    if (u->cp == 0x119Eu) {
        return (style == 0 || style == 3) ? VOWEL_O : VOWEL_A;
    }
    if (u->cp == 0x11A2u) {
        return VOWEL_YO;
    }
    return -1;
}

static size_t emit_archaic_syllable(const fold_tables *t, const fold_unit *u, size_t n, size_t k, int style,
                                    fold_out *out) {
    fold_hangul_style st;
    fold_internal_hangul_style(t, style == 2 ? 1u : 0u, &st);
    const char *init = archaic_init_str(u[k].cp);
    if (init != NULL) {
        put_cstr(out, init, u[k].src);
    } else {
        fold_internal_out_put_str(out, t, st.initial[jamo_index(&u[k])], u[k].src);
    }
    if (k + 1 < n && (jamo_kind(&u[k + 1]) == 1 || is_archaic_vowel(u[k + 1].cp))) {
        ++k;
        const char *vowel = archaic_vowel_str(u[k].cp, style);
        if (vowel != NULL) {
            put_cstr(out, vowel, u[k].src);
        } else {
            fold_internal_out_put_str(out, t, st.vowel[jamo_index(&u[k])], u[k].src);
        }
        if (k + 1 < n && (jamo_kind(&u[k + 1]) == 2 || is_archaic_final(u[k + 1].cp))) {
            ++k;
            const char *fin = archaic_final_str(u[k].cp);
            if (fin != NULL) {
                put_cstr(out, fin, u[k].src);
            } else {
                fold_internal_out_put_str(out, t, st.coda[FINAL_CODA[jamo_index(&u[k])]], u[k].src);
            }
        }
    }
    return k;
}

static void fold_lone_jamo(const fold_tables *t, const fold_unit *u, int style, fold_out *out) {
    const char *archaic = archaic_vowel_str(u->cp, style);
    if (archaic == NULL) {
        archaic = archaic_final_str(u->cp);
    }
    if (archaic == NULL) {
        archaic = archaic_init_str(u->cp);
    }
    if (archaic != NULL) {
        put_cstr(out, archaic, u->src);
        return;
    }
    fold_hangul_style st;
    fold_internal_hangul_style(t, 0u, &st);
    switch (jamo_kind(u)) {
    case 0: {
        int idx = jamo_index(u);
        if (idx == INIT_NULL) {
            fold_internal_out_put_bytes(out, "ng", 2, u->src);
        } else {
            fold_internal_out_put_str(out, t, st.initial[idx], u->src);
        }
        return;
    }
    case 1:
        fold_internal_out_put_str(out, t, st.vowel[jamo_index(u)], u->src);
        return;
    case 2:
        fold_internal_out_put_str(out, t, st.coda[FINAL_CODA[jamo_index(u)]], u->src);
        return;
    default:
        fold_internal_emit_primary(t, u, out);
        return;
    }
}

void fold_internal_hangul(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    hangul_syllable stack_buf[HANGUL_STACK_CAP];
    hangul_syllable *word = stack_buf;
    size_t alloc_bytes = 0;
    if (n > HANGUL_STACK_CAP) {
        if (n > SIZE_MAX / sizeof *word) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        alloc_bytes = n * sizeof *word;
        word = fold_internal_alloc(ctx->alloc, alloc_bytes, alignof(hangul_syllable));
        if (word == NULL) {
            out->status = FOLD_NO_MEMORY;
            return;
        }
    }

    size_t word_len = 0;
    for (size_t k = 0; k < n; ++k) {
        uint32_t cp = u[k].cp;
        if (cp >= 0xAC00u && cp <= 0xD7A3u) {
            int s = (int)(cp - 0xAC00u);
            word[word_len++] = (hangul_syllable){
                .initial = s / (21 * 28),
                .vowel = (s % (21 * 28)) / 28,
                .final_jamo = s % 28,
                .src = u[k].src,
            };
            continue;
        }
        if (jamo_kind(&u[k]) == 0 && k + 1 < n) {
            int mv = modern_vowel_for(&u[k + 1], style);
            if (mv >= 0) {
                int final_jamo = 0;
                if (k + 2 < n && jamo_kind(&u[k + 2]) == 2) {
                    final_jamo = jamo_index(&u[k + 2]);
                }
                word[word_len++] = (hangul_syllable){
                    .initial = jamo_index(&u[k]),
                    .vowel = mv,
                    .final_jamo = final_jamo,
                    .src = u[k].src,
                    .archaic = jamo_kind(&u[k + 1]) != 1,
                };
                k += final_jamo != 0 ? 2u : 1u;
                continue;
            }
            if (is_archaic_vowel(u[k + 1].cp)) {
                if (word_len > 0) {
                    fold_hangul_word(ctx, word, word_len, style, out);
                    word_len = 0;
                }
                k = emit_archaic_syllable(ctx->tables, u, n, k, style, out);
                continue;
            }
        }
        if (word_len > 0) {
            fold_hangul_word(ctx, word, word_len, style, out);
            word_len = 0;
        }
        if (is_archaic_init(cp)) {
            k = emit_archaic_syllable(ctx->tables, u, n, k, style, out);
            continue;
        }
        fold_lone_jamo(ctx->tables, &u[k], style, out);
    }
    if (word_len > 0) {
        fold_hangul_word(ctx, word, word_len, style, out);
    }

    if (alloc_bytes > 0) {
        fold_internal_free(ctx->alloc, word, alloc_bytes, alignof(hangul_syllable));
    }
}
