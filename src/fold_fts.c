#include "fold_internal.h"

static bool is_unspaced_script_cp(const fold_tables *t, uint32_t cp) {
    return cp >= 0x80u && fold_internal_is_unspaced(t, cp);
}

static bool is_ascii_alnum(uint32_t cp) {
    return (cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

static bool is_token_separator(uint32_t cp) {
    if (cp <= 0x20u || cp == 0x7Fu || fold_internal_is_unicode_space(cp)) {
        return true;
    }
    if (cp < 0x80u) {
        return !is_ascii_alnum(cp);
    }
    if ((cp >= 0x0080u && cp <= 0x009Fu) || (cp >= 0x00A1u && cp <= 0x00BFu) || (cp >= 0x0F0Bu && cp <= 0x0F14u) ||
        (cp >= 0x2010u && cp <= 0x206Fu)) {
        return true;
    }
    if (cp >= 0x3000u && cp <= 0x303Fu && cp != 0x3005u && cp != 0x3006u && cp != 0x3007u &&
        !(cp >= 0x3031u && cp <= 0x3035u) && cp != 0x303Bu && cp != 0x303Cu) {
        return true;
    }
    if ((cp >= 0xFF01u && cp <= 0xFF0Fu) || (cp >= 0xFF1Au && cp <= 0xFF20u) || (cp >= 0xFF3Bu && cp <= 0xFF40u) ||
        (cp >= 0xFF5Bu && cp <= 0xFF65u)) {
        return true;
    }
    return false;
}

static bool is_unspaced_cluster_ext(const fold_tables *t, uint32_t prev_cp, uint32_t next_cp) {
    if (is_token_separator(next_cp)) {
        return false;
    }
    if (fold_internal_cluster_ext(t, next_cp) != FOLD_CEXT_NONE) {
        return true;
    }
    if (fold_internal_cluster_ext(t, prev_cp) == FOLD_CEXT_LINKER) {
        uint32_t prev_sid = fold_internal_brahmic_script_id(t, prev_cp);
        fold_brahmic_char next_ch;
        uint32_t next_sid = 0;
        if (prev_sid != 0u && fold_internal_brahmic_char_ex(t, next_cp, &next_ch, NULL, &next_sid) &&
            next_sid == prev_sid) {
            fold_brahmic_role r = (fold_brahmic_role)next_ch.role;
            if (r == FOLD_BRAHMIC_CONSONANT || r == FOLD_BRAHMIC_VOWEL || r == FOLD_BRAHMIC_MEDIAL) {
                return true;
            }
        }
    }
    return false;
}

static bool is_latin_word_letter(const fold_tables *t, uint32_t cp) {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
        return true;
    }
    if (cp < 0x80u) {
        return false;
    }
    fold_script s = fold_script_of(fold_internal_entry_for(t, cp));
    return s == FOLD_SCRIPT_LATIN || s == FOLD_SCRIPT_LATIN_ALT || s == FOLD_SCRIPT_LATIN_VI ||
           s == FOLD_SCRIPT_LATIN_VI_ALT;
}

typedef struct token_slot {
    size_t off;
    size_t len;
    uint64_t hash;
} token_slot;

enum {
    TOKEN_SET_INLINE_SLOTS = 32,
};

/* The tokens written so far. A short text needs no allocation. */
typedef struct token_set {
    const fold_allocator *alloc;
    token_slot inline_slots[TOKEN_SET_INLINE_SLOTS];
    token_slot *slots;
    size_t count;
    size_t cap;
} token_set;

static uint64_t fnv1a_hash(const char *data, size_t len) {
    uint64_t h = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)(unsigned char)data[i];
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static void token_set_init(token_set *set, const fold_allocator *alloc) {
    *set = (token_set){.alloc = alloc, .cap = TOKEN_SET_INLINE_SLOTS};
    set->slots = set->inline_slots;
}

static void token_set_deinit(token_set *set) {
    if (set->slots != set->inline_slots) {
        fold_internal_free(set->alloc, set->slots, set->cap * sizeof(token_slot), alignof(token_slot));
    }
}

static bool token_set_grow(token_set *set) {
    if (set->cap > SIZE_MAX / 2 / sizeof(token_slot)) {
        return false;
    }
    size_t next_cap = set->cap * 2;
    token_slot *next = fold_internal_alloc(set->alloc, next_cap * sizeof(token_slot), alignof(token_slot));
    if (next == NULL) {
        return false;
    }
    memset(next, 0, next_cap * sizeof(token_slot));
    size_t mask = next_cap - 1;
    for (size_t i = 0; i < set->cap; i++) {
        if (set->slots[i].len == 0) {
            continue;
        }
        size_t idx = (size_t)(set->slots[i].hash & mask);
        while (next[idx].len != 0) {
            idx = (idx + 1) & mask;
        }
        next[idx] = set->slots[i];
    }
    token_set_deinit(set);
    set->slots = next;
    set->cap = next_cap;
    return true;
}

static bool emit_token(fold_out *out, token_set *set, const char *tok, size_t tok_len) {
    if (tok_len == 0 || out->status != FOLD_OK) {
        return out->status == FOLD_OK;
    }
    uint64_t hash = 0;
    if (set != NULL) {
        if ((set->count + 1) * 10 >= set->cap * 7) {
            if (!token_set_grow(set)) {
                out->status = FOLD_NO_MEMORY;
                return false;
            }
        }
        hash = fnv1a_hash(tok, tok_len);
        size_t mask = set->cap - 1;
        size_t idx = (size_t)(hash & mask);
        while (set->slots[idx].len != 0) {
            token_slot s = set->slots[idx];
            if (s.hash == hash && s.len == tok_len && memcmp(out->text + s.off, tok, tok_len) == 0) {
                return true;
            }
            idx = (idx + 1) & mask;
        }
        if (out->len > 0 && !fold_internal_out_put_bytes(out, " ", 1, 0)) {
            return false;
        }
        size_t off = out->len;
        if (!fold_internal_out_put_bytes(out, tok, tok_len, 0)) {
            return false;
        }
        set->slots[idx] = (token_slot){
            .off = off,
            .len = tok_len,
            .hash = hash,
        };
        set->count++;
        return true;
    }
    if (out->len > 0 && !fold_internal_out_put_bytes(out, " ", 1, 0)) {
        return false;
    }
    return fold_internal_out_put_bytes(out, tok, tok_len, 0);
}

typedef struct apos_accum {
    char buf[128];
    size_t len;
    bool active;
    bool overflow;
} apos_accum;

static void apos_append(apos_accum *acc, const char *part, size_t part_len) {
    if (acc->overflow || part_len > sizeof acc->buf - acc->len) {
        acc->overflow = true;
        return;
    }
    if (part_len > 0) {
        memcpy(acc->buf + acc->len, part, part_len);
        acc->len += part_len;
    }
}

static bool apos_flush(fold_out *out, token_set *set, apos_accum *acc, const char *part, size_t part_len) {
    if (!acc->active) {
        return true;
    }
    apos_append(acc, part, part_len);
    bool ok = true;
    if (!acc->overflow && acc->len > 0) {
        ok = emit_token(out, set, acc->buf, acc->len);
    }
    acc->len = 0;
    acc->active = false;
    acc->overflow = false;
    return ok;
}

static bool tokenize_utf8(const fold_tables *t, fold_out *out, token_set *set, const char *text, size_t len) {
    size_t tok_start = 0;
    bool in_tok = false;
    uint32_t last_cp = 0;
    apos_accum apos = {0};
    size_t pos = 0;
    while (pos < len && out->status == FOLD_OK) {
        uint32_t cp = (unsigned char)text[pos];
        if (is_ascii_alnum(cp)) {
            tok_start = in_tok ? tok_start : pos;
            in_tok = true;
            last_cp = cp;
            pos++;
            continue;
        }
        size_t step = fold_internal_decode_utf8(text, len, pos, &cp);
        if (cp == '\'' && in_tok && is_latin_word_letter(t, last_cp) && pos + step < len) {
            uint32_t next_cp = 0;
            (void)fold_internal_decode_utf8(text, len, pos + step, &next_cp);
            if (is_latin_word_letter(t, next_cp)) {
                size_t part_len = pos - tok_start;
                if (!emit_token(out, set, text + tok_start, part_len)) {
                    return false;
                }
                apos.active = true;
                apos_append(&apos, text + tok_start, part_len);
                in_tok = false;
                pos += step;
                continue;
            }
        }
        if (is_token_separator(cp)) {
            if (in_tok) {
                size_t part_len = pos - tok_start;
                if (!emit_token(out, set, text + tok_start, part_len) ||
                    !apos_flush(out, set, &apos, text + tok_start, part_len)) {
                    return false;
                }
                in_tok = false;
            } else {
                apos.active = false;
                apos.len = 0;
                apos.overflow = false;
            }
            pos += step;
            continue;
        }
        if (is_unspaced_script_cp(t, cp)) {
            if (in_tok) {
                size_t part_len = pos - tok_start;
                if (!emit_token(out, set, text + tok_start, part_len) ||
                    !apos_flush(out, set, &apos, text + tok_start, part_len)) {
                    return false;
                }
                in_tok = false;
            }
            size_t cluster_start = pos;
            uint32_t prev_cp = cp;
            pos += step;
            while (pos < len) {
                uint32_t next_cp = 0;
                size_t next_step = fold_internal_decode_utf8(text, len, pos, &next_cp);
                if (!is_unspaced_cluster_ext(t, prev_cp, next_cp)) {
                    break;
                }
                prev_cp = next_cp;
                pos += next_step;
            }
            if (!emit_token(out, set, text + cluster_start, pos - cluster_start)) {
                return false;
            }
            continue;
        }
        if (!in_tok) {
            tok_start = pos;
            in_tok = true;
        }
        last_cp = cp;
        pos += step;
    }
    if (in_tok && out->status == FOLD_OK) {
        size_t part_len = len - tok_start;
        if (!emit_token(out, set, text + tok_start, part_len) ||
            !apos_flush(out, set, &apos, text + tok_start, part_len)) {
            return false;
        }
    }
    return out->status == FOLD_OK;
}

static bool cluster_push_cp(const fold_allocator *alloc, char **buf, size_t *len, size_t *cap, char *stack_buf,
                            uint32_t cp, fold_status *status) {
    char encoded[4];
    size_t enc_len = fold_internal_encode_utf8(cp, encoded);
    if (*len > SIZE_MAX - enc_len) {
        *status = FOLD_OVERFLOW;
        return false;
    }
    size_t needed = *len + enc_len;
    if (needed > *cap) {
        size_t next_cap = *cap;
        while (next_cap < needed) {
            if (next_cap > SIZE_MAX / 2) {
                next_cap = needed;
                break;
            }
            next_cap *= 2;
        }
        char *next = NULL;
        if (*buf == stack_buf) {
            next = fold_internal_alloc(alloc, next_cap, 1);
            if (next != NULL && *len > 0) {
                memcpy(next, stack_buf, *len);
            }
        } else {
            next = fold_internal_realloc(alloc, *buf, *cap, next_cap, 1);
        }
        if (next == NULL) {
            *status = FOLD_NO_MEMORY;
            return false;
        }
        *buf = next;
        *cap = next_cap;
    }
    memcpy(*buf + *len, encoded, enc_len);
    *len += enc_len;
    return true;
}

static bool emit_surface_unspaced(const fold_tables *t, const fold_allocator *alloc, fold_out *out, token_set *set,
                                  const uint32_t *cps, size_t n) {
    char stack_buf[64];
    char *buf = stack_buf;
    size_t cap = sizeof stack_buf;
    for (size_t i = 0; i < n && out->status == FOLD_OK;) {
        uint32_t cp = cps[i];
        if (is_token_separator(cp) || !is_unspaced_script_cp(t, cp)) {
            i++;
            continue;
        }
        size_t len = 0;
        if (!cluster_push_cp(alloc, &buf, &len, &cap, stack_buf, cp, &out->status)) {
            break;
        }
        uint32_t prev_cp = cp;
        i++;
        while (i < n && is_unspaced_cluster_ext(t, prev_cp, cps[i])) {
            if (!cluster_push_cp(alloc, &buf, &len, &cap, stack_buf, cps[i], &out->status)) {
                break;
            }
            prev_cp = cps[i];
            i++;
        }
        if (out->status != FOLD_OK || !emit_token(out, set, buf, len)) {
            break;
        }
    }
    if (buf != stack_buf) {
        fold_internal_free(alloc, buf, cap, 1);
    }
    return out->status == FOLD_OK;
}

static uint32_t simplified_han_cp(const fold_tables *t, uint32_t cp) {
    uint32_t e = fold_internal_entry_for(t, cp);
    fold_kind k = fold_kind_of(e);
    if (k == FOLD_KIND_CHAR) {
        return fold_payload_of(e);
    }
    if (k == FOLD_KIND_POOL) {
        fold_str_view v = fold_pool_slice(t, fold_payload_of(e), fold_length_of(e));
        uint32_t first = 0;
        size_t step = fold_internal_decode_utf8(v.data, v.len, 0, &first);
        if (step > 0 && step == v.len) {
            return first;
        }
    }
    return cp;
}

static bool emit_joined_reading(const fold_tables *t, fold_out *out, token_set *set, fold_str s) {
    fold_str_view v = fold_pool_view(t, s);
    if (v.len == 0) {
        return true;
    }
    char joined[256];
    size_t jlen = 0;
    for (size_t i = 0; i < v.len && jlen < sizeof joined; i++) {
        if (v.data[i] != ' ') {
            joined[jlen++] = v.data[i];
        }
    }
    return emit_token(out, set, joined, jlen);
}

static bool emit_han_run_joined(const fold_tables *t, const fold_selection *selection, const fold_allocator *alloc,
                                fold_out *out, token_set *set, const uint32_t *cps, size_t n) {
    if (n < 2 || t->chinese_longest < 2) {
        return true;
    }
    if (n > SIZE_MAX / 4 || n + 1 > SIZE_MAX / sizeof(size_t)) {
        out->status = FOLD_OVERFLOW;
        return false;
    }
    char *keys = fold_internal_alloc(alloc, n * 4, 1);
    size_t *offs = fold_internal_alloc(alloc, (n + 1) * sizeof(size_t), alignof(size_t));
    if (keys == NULL || offs == NULL) {
        fold_internal_free(alloc, keys, n * 4, 1);
        fold_internal_free(alloc, offs, (n + 1) * sizeof(size_t), alignof(size_t));
        out->status = FOLD_NO_MEMORY;
        return false;
    }
    size_t klen = 0;
    uint32_t prev = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t cp = cps[i];
        if ((cp == 0x3005u || cp == 0x303Bu) && prev != 0u) {
            cp = prev;
        }
        prev = cp;
        offs[i] = klen;
        klen += fold_internal_encode_utf8(simplified_han_cp(t, cp), keys + klen);
    }
    offs[n] = klen;

    size_t words_end = fold_internal_selected(selection, FOLD_SCRIPT_HAN, FOLD_HAN_PINYIN_STYLE) ? n : 0;
    for (size_t first = 0; first < words_end && out->status == FOLD_OK;) {
        size_t avail = n - first;
        size_t max_c = (size_t)t->chinese_longest < avail ? (size_t)t->chinese_longest : avail;
        size_t matched = 1;
        for (size_t c = max_c; c >= 2; c--) {
            fold_word w = {0};
            if (fold_internal_find_word(t, &t->zh_words, keys + offs[first], offs[first + c] - offs[first], &w)) {
                (void)emit_joined_reading(t, out, set, w.value);
                (void)emit_joined_reading(t, out, set, w.alternate);
                matched = c;
                break;
            }
        }
        first += matched;
    }
    for (size_t end = words_end; end > 0 && out->status == FOLD_OK;) {
        size_t max_c = (size_t)t->chinese_longest < end ? (size_t)t->chinese_longest : end;
        size_t matched = 1;
        for (size_t c = max_c; c >= 2; c--) {
            fold_word w = {0};
            size_t start = end - c;
            if (fold_internal_find_word(t, &t->zh_words, keys + offs[start], offs[end] - offs[start], &w)) {
                (void)emit_joined_reading(t, out, set, w.value);
                (void)emit_joined_reading(t, out, set, w.alternate);
                matched = c;
                break;
            }
        }
        end -= matched;
    }

    fold_internal_free(alloc, offs, (n + 1) * sizeof(size_t), alignof(size_t));
    fold_internal_free(alloc, keys, n * 4, 1);
    if (n <= 4 && out->status == FOLD_OK) {
        fold_all_result sub = {0};
        fold_status st = fold_internal_all_folds_utf32(t, alloc, cps, n, NULL, false, false, selection, &sub, NULL);
        if (st == FOLD_OK) {
            for (size_t i = 1; i < sub.count && out->status == FOLD_OK; i++) {
                (void)tokenize_utf8(t, out, set, sub.items[i].text, sub.items[i].text_len);
            }
            fold_all_free(alloc, &sub);
        } else {
            out->status = st;
        }
    }
    return out->status == FOLD_OK;
}

static bool emit_chinese_joined_words(const fold_tables *t, const fold_selection *selection,
                                      const fold_allocator *alloc, fold_out *out, token_set *set, const uint32_t *cps,
                                      size_t n) {
    size_t i = 0;
    while (i < n && out->status == FOLD_OK) {
        if (fold_script_of(fold_internal_entry_for(t, cps[i])) != FOLD_SCRIPT_HAN) {
            i++;
            continue;
        }
        size_t j = i + 1;
        while (j < n && fold_script_of(fold_internal_entry_for(t, cps[j])) == FOLD_SCRIPT_HAN) {
            j++;
        }
        if (j - i >= 2 && !emit_han_run_joined(t, selection, alloc, out, set, cps + i, j - i)) {
            return false;
        }
        i = j;
    }
    return out->status == FOLD_OK;
}

static bool emit_thai_run_joined(const fold_tables *t, const fold_selection *selection, const fold_allocator *alloc,
                                 fold_out *out, token_set *set, const uint32_t *cps, size_t n) {
    if (n < 2 || n > 64) {
        return true;
    }
    fold_unit units[64];
    for (size_t i = 0; i < n; i++) {
        units[i] = (fold_unit){
            .cp = cps[i],
            .entry = fold_internal_entry_for(t, cps[i]),
            .src = (uint32_t)i,
        };
    }
    for (int style = 1; style <= 2 && out->status == FOLD_OK; style++) {
        if (!fold_internal_selected(selection, fold_script_of(units[0].entry), style)) {
            continue;
        }
        fold_out joined = {0};
        fold_internal_out_init(&joined, alloc, false, n * 4);
        fold_ctx ctx = {
            .tables = t,
            .alloc = alloc,
            .token_spaces = false,
        };
        fold_internal_thai(&ctx, units, n, style, &joined);
        if (joined.status == FOLD_OK) {
            (void)tokenize_utf8(t, out, set, joined.text, joined.len);
        } else {
            out->status = joined.status;
        }
        fold_internal_out_deinit(&joined);
    }
    return out->status == FOLD_OK;
}

static bool emit_thai_joined_words(const fold_tables *t, const fold_selection *selection, const fold_allocator *alloc,
                                   fold_out *out, token_set *set, const uint32_t *cps, size_t n) {
    size_t i = 0;
    while (i < n && out->status == FOLD_OK) {
        fold_script s = fold_script_of(fold_internal_entry_for(t, cps[i]));
        if (s != FOLD_SCRIPT_THAI && s != FOLD_SCRIPT_LAO) {
            i++;
            continue;
        }
        size_t j = i + 1;
        while (j < n) {
            fold_script sj = fold_script_of(fold_internal_entry_for(t, cps[j]));
            if (sj != s && sj != FOLD_SCRIPT_INHERITED) {
                break;
            }
            j++;
        }
        if (j - i >= 2 && !emit_thai_run_joined(t, selection, alloc, out, set, cps + i, j - i)) {
            return false;
        }
        i = j;
    }
    return out->status == FOLD_OK;
}

static bool emit_tibetan_run_joined(const fold_tables *t, const fold_selection *selection, const fold_allocator *alloc,
                                    fold_out *out, token_set *set, const uint32_t *cps, size_t n) {
    if (n < 2 || n > 64) {
        return true;
    }
    fold_unit units[64];
    for (size_t i = 0; i < n; i++) {
        units[i] = (fold_unit){
            .cp = cps[i],
            .entry = fold_internal_entry_for(t, cps[i]),
            .src = (uint32_t)i,
        };
    }
    for (int style = 1; style <= 2 && out->status == FOLD_OK; style++) {
        if (!fold_internal_selected(selection, FOLD_SCRIPT_TIBETAN, style)) {
            continue;
        }
        fold_out joined = {0};
        fold_internal_out_init(&joined, alloc, false, n * 4);
        fold_ctx ctx = {
            .tables = t,
            .alloc = alloc,
            .token_spaces = false,
        };
        fold_internal_tibetan(&ctx, units, n, style, &joined);
        if (joined.status == FOLD_OK) {
            (void)tokenize_utf8(t, out, set, joined.text, joined.len);
        } else {
            out->status = joined.status;
        }
        fold_internal_out_deinit(&joined);
    }
    return out->status == FOLD_OK;
}

static bool emit_tibetan_joined_words(const fold_tables *t, const fold_selection *selection,
                                      const fold_allocator *alloc, fold_out *out, token_set *set, const uint32_t *cps,
                                      size_t n) {
    size_t i = 0;
    while (i < n && out->status == FOLD_OK) {
        fold_script s = fold_script_of(fold_internal_entry_for(t, cps[i]));
        if (s != FOLD_SCRIPT_TIBETAN || (cps[i] >= 0x0F0Du && cps[i] <= 0x0F14u)) {
            i++;
            continue;
        }
        size_t j = i + 1;
        while (j < n) {
            if (cps[j] >= 0x0F0Du && cps[j] <= 0x0F14u) {
                break;
            }
            fold_script sj = fold_script_of(fold_internal_entry_for(t, cps[j]));
            if (sj != FOLD_SCRIPT_TIBETAN && sj != FOLD_SCRIPT_INHERITED) {
                break;
            }
            j++;
        }
        if (j - i >= 2 && !emit_tibetan_run_joined(t, selection, alloc, out, set, cps + i, j - i)) {
            return false;
        }
        i = j;
    }
    return out->status == FOLD_OK;
}

static bool emit_japanese_run_joined(const fold_tables *t, const fold_selection *selection, const fold_allocator *alloc,
                                     fold_out *out, token_set *set, const uint32_t *cps, size_t n, uint32_t mask,
                                     uint32_t before) {
    if (n < 2 || n > 32) {
        return true;
    }
    fold_unit units[32];
    for (size_t i = 0; i < n; i++) {
        units[i] = (fold_unit){
            .cp = cps[i],
            .entry = fold_internal_entry_for(t, cps[i]),
            .src = (uint32_t)i,
        };
    }
    for (int style = 1; style <= 2 && out->status == FOLD_OK; style++) {
        if (!fold_internal_selected(selection, FOLD_SCRIPT_KANA, style)) {
            continue;
        }
        fold_out joined = {0};
        fold_internal_out_init(&joined, alloc, false, n * 6);
        fold_ctx ctx = {
            .tables = t,
            .alloc = alloc,
            .mask = mask,
            .before = before,
            .token_spaces = false,
        };
        fold_internal_japanese_run(&ctx, units, n, style, &joined);
        if (joined.status == FOLD_OK) {
            (void)tokenize_utf8(t, out, set, joined.text, joined.len);
        } else {
            out->status = joined.status;
        }
        fold_internal_out_deinit(&joined);
    }
    return out->status == FOLD_OK;
}

static bool emit_japanese_joined_words(const fold_tables *t, const fold_selection *selection,
                                       const fold_allocator *alloc, fold_out *out, token_set *set, const uint32_t *cps,
                                       size_t n) {
    uint32_t full_mask = 0;
    for (size_t k = 0; k < n; k++) {
        full_mask |= fold_mask_of(fold_script_of(fold_internal_entry_for(t, cps[k])));
    }
    size_t i = 0;
    while (i < n && out->status == FOLD_OK) {
        fold_script s = fold_script_of(fold_internal_entry_for(t, cps[i]));
        if (s != FOLD_SCRIPT_HAN && s != FOLD_SCRIPT_KANA) {
            i++;
            continue;
        }
        size_t j = i + 1;
        while (j < n) {
            fold_script sj = fold_script_of(fold_internal_entry_for(t, cps[j]));
            if (sj != FOLD_SCRIPT_HAN && sj != FOLD_SCRIPT_KANA && sj != FOLD_SCRIPT_INHERITED) {
                break;
            }
            j++;
        }
        uint32_t before = i > 0 ? cps[i - 1] : 0u;
        if (j - i >= 2 && !emit_japanese_run_joined(t, selection, alloc, out, set, cps + i, j - i, full_mask, before)) {
            return false;
        }
        i = j;
    }
    return out->status == FOLD_OK;
}

static fold_status decode_nfc_utf32(const fold_tables *t, const fold_allocator *alloc, const char *src, size_t src_len,
                                    uint32_t **out_cps, size_t *out_len, size_t *out_cap) {
    *out_cps = NULL;
    *out_len = 0;
    *out_cap = 0;
    if (src_len == 0) {
        return FOLD_OK;
    }
    if (src_len > SIZE_MAX / sizeof(uint32_t)) {
        return FOLD_OVERFLOW;
    }
    uint32_t *cps = fold_internal_alloc(alloc, src_len * sizeof(uint32_t), alignof(uint32_t));
    if (cps == NULL) {
        return FOLD_NO_MEMORY;
    }
    size_t len = 0;
    size_t pos = 0;
    while (pos < src_len) {
        uint32_t cp = 0;
        pos += fold_internal_decode_utf8(src, src_len, pos, &cp);
        cps[len++] = cp;
    }
    if (fold_internal_needs_composition(t, cps, len)) {
        uint32_t *comp = NULL;
        size_t comp_len = 0;
        fold_status st = fold_internal_compose_cps(t, alloc, cps, len, &comp, NULL, &comp_len);
        fold_internal_free(alloc, cps, src_len * sizeof(uint32_t), alignof(uint32_t));
        if (st != FOLD_OK) {
            return st;
        }
        *out_cps = comp;
        *out_len = comp_len;
        *out_cap = comp_len;
        return FOLD_OK;
    }
    *out_cps = cps;
    *out_len = len;
    *out_cap = src_len;
    return FOLD_OK;
}

static bool is_ascii(const char *src, size_t len) {
    size_t i = 0;
    while (i < len && (unsigned char)src[i] < 0x80u) {
        i++;
    }
    return i == len;
}

static fold_status fts_surface_text(const fold_tables *t, const fold_allocator *alloc, const char *text, size_t len,
                                    fold_result *out) {
    fold_out tokens = {0};
    fold_internal_out_init(&tokens, alloc, false, len + 16);
    (void)tokenize_utf8(t, &tokens, NULL, text, len);
    return fold_internal_out_take(&tokens, out);
}

static fold_status fts_surface_only(const fold_tables *t, const fold_allocator *alloc, const uint32_t *cps, size_t len,
                                    fold_result *out) {
    fold_out nfc_utf8 = {0};
    fold_internal_out_init(&nfc_utf8, alloc, false, len);
    for (size_t i = 0; i < len && nfc_utf8.status == FOLD_OK; i++) {
        (void)fold_internal_out_put_cp(&nfc_utf8, cps[i], 0);
    }
    if (nfc_utf8.status != FOLD_OK) {
        fold_status st = nfc_utf8.status;
        fold_internal_out_deinit(&nfc_utf8);
        return st;
    }

    fold_status st = fts_surface_text(t, alloc, nfc_utf8.text, nfc_utf8.len, out);
    fold_internal_out_deinit(&nfc_utf8);
    return st;
}

/* ASCII has one reading, whose tokens are the whole output. Consumes the folded text. */
static fold_status fts_ascii(const fold_tables *t, const fold_allocator *alloc, fold_result *folded, fold_result *out) {
    size_t word = 0;
    while (word < folded->text_len && is_ascii_alnum((unsigned char)folded->text[word])) {
        word++;
    }
    if (word == folded->text_len) {
        *out = *folded;
        return FOLD_OK;
    }
    fold_out tokens = {0};
    token_set set;
    token_set_init(&set, alloc);
    fold_internal_out_init(&tokens, alloc, false, folded->text_len + 1);
    (void)tokenize_utf8(t, &tokens, &set, folded->text, folded->text_len);
    token_set_deinit(&set);
    fold_result_free(alloc, folded);
    return fold_internal_out_take(&tokens, out);
}

fold_status fold_fts_tokens(const fold_tables *tables, const fold_allocator *alloc, const char *src, size_t src_len,
                            uint32_t flags, const fold_options *options, fold_result *out) {
    uint32_t valid_flags = FOLD_FTS_SURFACE_ONLY | FOLD_FTS_FOLDED_ONLY | FOLD_FTS_NO_ALTERNATES;
    if (out == NULL || (src == NULL && src_len > 0) || (flags & ~valid_flags) != 0u ||
        !fold_internal_valid_options(options)) {
        return FOLD_INVALID_ARGUMENT;
    }
    bool surface_only = (flags & FOLD_FTS_SURFACE_ONLY) != 0u;
    bool folded_only = (flags & FOLD_FTS_FOLDED_ONLY) != 0u;
    bool no_alternates = (flags & FOLD_FTS_NO_ALTERNATES) != 0u;
    if (surface_only && folded_only) {
        return FOLD_INVALID_ARGUMENT;
    }

    fold_allocator resolved_alloc = {0};
    fold_status st = fold_internal_resolve_alloc(alloc, &resolved_alloc);
    if (st != FOLD_OK) {
        return st;
    }
    const fold_tables *t = NULL;
    st = fold_internal_resolve_tables(tables, &t);
    if (st != FOLD_OK) {
        return st;
    }
    if (src_len == 0) {
        fold_out empty = {0};
        fold_internal_out_init(&empty, &resolved_alloc, false, 0);
        return fold_internal_out_take(&empty, out);
    }

    if (surface_only && is_ascii(src, src_len)) {
        return fts_surface_text(t, &resolved_alloc, src, src_len, out);
    }
    fold_result ascii = {0};
    if (!surface_only && fold_internal_fold_ascii(&resolved_alloc, src, src_len, false, &ascii, &st)) {
        return st == FOLD_OK ? fts_ascii(t, &resolved_alloc, &ascii, out) : st;
    }

    uint32_t *cps = NULL;
    size_t cp_len = 0;
    size_t cp_cap = 0;
    st = decode_nfc_utf32(t, &resolved_alloc, src, src_len, &cps, &cp_len, &cp_cap);
    if (st != FOLD_OK) {
        return st;
    }
    if (surface_only) {
        st = fts_surface_only(t, &resolved_alloc, cps, cp_len, out);
        fold_internal_free(&resolved_alloc, cps, cp_cap * sizeof(uint32_t), alignof(uint32_t));
        return st;
    }

    fold_out tok_out = {0};
    token_set set;
    token_set_init(&set, &resolved_alloc);
    fold_internal_out_init(&tok_out, &resolved_alloc, false, src_len * 2 + 16);
    if (!folded_only) {
        (void)emit_surface_unspaced(t, &resolved_alloc, &tok_out, &set, cps, cp_len);
    }

    if (tok_out.status == FOLD_OK && no_alternates) {
        fold_result primary = {0};
        st = fold_internal_primary_utf32(t, &resolved_alloc, cps, cp_len, true, &primary);
        if (st == FOLD_OK) {
            (void)tokenize_utf8(t, &tok_out, &set, primary.text, primary.text_len);
            fold_result_free(&resolved_alloc, &primary);
        } else {
            tok_out.status = st;
        }
    } else if (tok_out.status == FOLD_OK) {
        fold_selection selection;
        fold_internal_select(t, options, &selection);
        fold_all_result all = {0};
        st = fold_internal_all_folds_utf32(t, &resolved_alloc, cps, cp_len, NULL, false, true, &selection, &all, NULL);
        if (st == FOLD_OK) {
            for (size_t i = 0; i < all.count && tok_out.status == FOLD_OK; i++) {
                (void)tokenize_utf8(t, &tok_out, &set, all.items[i].text, all.items[i].text_len);
            }
            fold_all_free(&resolved_alloc, &all);
            if (tok_out.status == FOLD_OK) {
                (void)emit_chinese_joined_words(t, &selection, &resolved_alloc, &tok_out, &set, cps, cp_len);
                (void)emit_thai_joined_words(t, &selection, &resolved_alloc, &tok_out, &set, cps, cp_len);
                (void)emit_tibetan_joined_words(t, &selection, &resolved_alloc, &tok_out, &set, cps, cp_len);
                (void)emit_japanese_joined_words(t, &selection, &resolved_alloc, &tok_out, &set, cps, cp_len);
            }
        } else {
            tok_out.status = st;
        }
    }

    fold_internal_free(&resolved_alloc, cps, cp_cap * sizeof(uint32_t), alignof(uint32_t));
    token_set_deinit(&set);
    return fold_internal_out_take(&tok_out, out);
}
