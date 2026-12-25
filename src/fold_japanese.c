#include "fold_internal.h"

enum {
    KANA_BUF_CAP = 32,
    KANA_READING_CAP = 256,
    HAN_STACK_CAP = 64,
    HAN_MAX_CHAR_READINGS = 16,
    JA_OKU_MAX_KANA = 16,
    PINYIN_MAX_SPAN_OPTIONS = 64,
    PINYIN_MAX_WEIGHTED_ATTEMPTS = 256,
};

typedef struct kana_buf {
    char data[KANA_BUF_CAP];
    size_t len;
} kana_buf;

static bool is_ascii_vowel(char c) {
    return c == 'a' || c == 'i' || c == 'u' || c == 'e' || c == 'o';
}

static bool is_kana_unit(const fold_unit *u) {
    return fold_kind_of(u->entry) == FOLD_KIND_SCRIPT && fold_script_of(u->entry) == FOLD_SCRIPT_KANA;
}

static void kana_buf_append(kana_buf *b, const char *s, size_t n) {
    size_t avail = KANA_BUF_CAP - b->len;
    size_t copy = n < avail ? n : avail;
    if (copy > 0) {
        memcpy(b->data + b->len, s, copy);
        b->len += copy;
    }
}

static void kana_buf_view(kana_buf *b, fold_str_view v) {
    kana_buf_append(b, v.data, v.len);
}

static void kana_combine(const fold_tables *t, const fold_kana_info *syl, const fold_kana_info *small, kana_buf *r) {
    fold_str_view sm = fold_pool_view(t, small->wapuro);
    fold_str_view c = fold_pool_view(t, syl->consonant);
    char v = (char)syl->vowel;
    if (sm.len == 1 && sm.data[0] == v) {
        kana_buf_view(r, fold_pool_view(t, syl->wapuro));
        kana_buf_view(r, sm);
        return;
    }
    bool palatal = (c.len == 2 && c.data[0] == 's' && c.data[1] == 'h') ||
                   (c.len == 2 && c.data[0] == 'c' && c.data[1] == 'h') || (c.len == 1 && c.data[0] == 'j');
    if (sm.len > 0 && sm.data[0] == 'y') {
        kana_buf_view(r, c);
        if (palatal) {
            kana_buf_append(r, sm.data + 1, sm.len - 1);
        } else {
            kana_buf_view(r, sm);
        }
        return;
    }
    if (sm.len == 2 && sm.data[0] == 'w' && sm.data[1] == 'a') {
        kana_buf_view(r, c);
        kana_buf_view(r, sm);
        return;
    }
    if (v == 'i') {
        kana_buf_view(r, c);
        if (!palatal) {
            kana_buf_append(r, "y", 1);
        }
        kana_buf_view(r, sm);
        return;
    }
    if (v == 'u') {
        kana_buf_view(r, fold_pool_view(t, syl->combine));
        kana_buf_view(r, sm);
        return;
    }
    kana_buf_view(r, c);
    kana_buf_view(r, sm);
}

static void kana_geminate(kana_buf *r) {
    if (r->len == 0 || is_ascii_vowel(r->data[0]) || r->data[0] == 'n' || r->len + 1 > KANA_BUF_CAP) {
        return;
    }
    char prefix = r->data[0] == 'c' ? 't' : r->data[0];
    memmove(r->data + 1, r->data, r->len);
    r->data[0] = prefix;
    r->len += 1;
}

static bool kana_resolve_iteration(const fold_tables *t, const fold_unit *u, size_t k, int style, bool has_last,
                                   const fold_kana_info *last_info, fold_kana_info *info, fold_out *out,
                                   char *last_vowel) {
    if (style == 0) {
        uint32_t out_cp = info->hira != 0u ? info->hira : u[k].cp;
        fold_internal_out_put_cp(out, out_cp, u[k].src);
        *last_vowel = '\0';
        return false;
    }
    /* Skip the lower half of a two-char vertical repeat mark (U+3033/U+3034 + U+3035). */
    if (u[k].cp == 0x3035u && k > 0 && (u[k - 1].cp == 0x3033u || u[k - 1].cp == 0x3034u)) {
        return false;
    }
    if (!has_last) {
        return false;
    }
    if (info->kind == FOLD_KANA_VOICED_ITERATION && last_info->voiced != 0u) {
        fold_internal_kana_info(t, last_info->voiced, info);
    } else {
        *info = *last_info;
    }
    return true;
}

void fold_internal_kana(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool hepburn = style == 2;
    bool combines = style != 0;
    bool pending_gemination = false;
    bool has_last = false;
    fold_kana_info last_info = {0};
    char last_vowel = '\0';

    for (size_t k = 0; k < n; ++k) {
        if (!is_kana_unit(&u[k])) {
            fold_internal_emit_primary(t, &u[k], out);
            last_vowel = '\0';
            continue;
        }
        fold_kana_info info;
        fold_internal_kana_info(t, fold_payload_of(u[k].entry), &info);
        uint32_t src = u[k].src;
        switch ((fold_kana_kind)info.kind) {
        case FOLD_KANA_NONE:
        case FOLD_KANA_DAKUTEN:
        case FOLD_KANA_HANDAKUTEN:
            continue;
        case FOLD_KANA_LONG:
            if (style == 1 && last_vowel != '\0') {
                fold_internal_out_put_bytes(out, &last_vowel, 1u, src);
            }
            continue;
        case FOLD_KANA_SOKUON:
            pending_gemination = true;
            continue;
        case FOLD_KANA_ITERATION:
        case FOLD_KANA_VOICED_ITERATION:
            if (!kana_resolve_iteration(t, u, k, style, has_last, &last_info, &info, out, &last_vowel)) {
                continue;
            }
            break;
        case FOLD_KANA_SYLLABLE:
        case FOLD_KANA_MORAIC:
        case FOLD_KANA_SMALL:
            break;
        }
        if (k + 1 < n && is_kana_unit(&u[k + 1])) {
            fold_kana_info mark;
            fold_internal_kana_info(t, fold_payload_of(u[k + 1].entry), &mark);
            if (mark.kind == FOLD_KANA_DAKUTEN || mark.kind == FOLD_KANA_HANDAKUTEN) {
                uint32_t id = mark.kind == FOLD_KANA_DAKUTEN ? info.voiced : info.semivoiced;
                if (id != 0u) {
                    fold_internal_kana_info(t, id, &info);
                }
                ++k;
            }
        }
        kana_buf reading = {0};
        bool combined = false;
        if (combines && info.kind == FOLD_KANA_SYLLABLE && info.vowel != 0u && k + 1 < n && is_kana_unit(&u[k + 1])) {
            fold_kana_info small_info;
            fold_internal_kana_info(t, fold_payload_of(u[k + 1].entry), &small_info);
            if (small_info.kind == FOLD_KANA_SMALL) {
                kana_combine(t, &info, &small_info, &reading);
                combined = true;
                ++k;
            }
        }
        if (!combined) {
            kana_buf_view(&reading, fold_pool_view(t, hepburn ? info.hepburn : info.wapuro));
        }
        if (pending_gemination) {
            kana_geminate(&reading);
            pending_gemination = false;
        }
        last_info = info;
        has_last = true;
        if (hepburn && !combined && info.kind == FOLD_KANA_SYLLABLE && (info.consonant & 0xFFu) == 0u &&
            reading.len == 1 && last_vowel != '\0') {
            char v = reading.data[0];
            if ((v == last_vowel && v != 'i') || (last_vowel == 'o' && v == 'u')) {
                continue;
            }
        }
        fold_internal_out_put_bytes(out, reading.data, reading.len, src);
        last_vowel =
            reading.len > 0 && is_ascii_vowel(reading.data[reading.len - 1]) ? reading.data[reading.len - 1] : '\0';
    }
}

static bool is_iteration_mark(uint32_t cp) {
    return cp == 0x3005u || cp == 0x303Bu;
}

static bool is_erhua_cp(uint32_t cp) {
    return cp == 0x513Fu || cp == 0x5152u;
}

static bool is_han_entry(uint32_t entry) {
    return fold_script_of(entry) == FOLD_SCRIPT_HAN && fold_kind_of(entry) != FOLD_KIND_SCRIPT;
}

static void emit_surface(const fold_tables *t, uint32_t cp, uint32_t src, fold_out *out) {
    fold_unit unit = {
        .cp = cp,
        .entry = fold_internal_entry_for(t, cp),
        .src = src,
    };
    fold_internal_emit_primary(t, &unit, out);
}

static uint32_t simplified_han(const fold_tables *t, uint32_t cp) {
    uint32_t entry = fold_internal_entry_for(t, cp);
    fold_kind kind = fold_kind_of(entry);
    if (kind == FOLD_KIND_CHAR) {
        return fold_payload_of(entry);
    }
    if (kind == FOLD_KIND_POOL) {
        fold_str_view form = fold_pool_slice(t, fold_payload_of(entry), fold_length_of(entry));
        uint32_t decoded = 0;
        size_t consumed = fold_internal_decode_utf8(form.data, form.len, 0, &decoded);
        if (consumed > 0 && consumed == form.len) {
            return decoded;
        }
    }
    return cp;
}

static bool is_chinese_function_word(uint32_t cp) {
    switch (cp) {
    case 0x7684u:
    case 0x4E86u:
    case 0x7740u:
    case 0x8457u:
    case 0x5730u:
    case 0x5F97u:
    case 0x90FDu:
    case 0x4E5Fu:
    case 0x548Cu:
    case 0x5C31u:
    case 0x5728u:
    case 0x662Fu:
    case 0x4E0Du:
    case 0x5F88u:
    case 0x8FD8u:
    case 0x53C8u:
    case 0x624Du:
    case 0x628Au:
    case 0x88ABu:
    case 0x7ED9u:
    case 0x8BA9u:
    case 0x4ECEu:
    case 0x5411u:
    case 0x5BF9u:
    case 0x4E0Eu:
    case 0x8DDFu:
    case 0x4E3Au:
    case 0x4EE5u:
    case 0x800Cu:
    case 0x5E76u:
    case 0x6216u:
    case 0x5417u:
    case 0x5462u:
    case 0x5427u:
    case 0x554Au:
    case 0x4E48u:
    case 0x8FC7u:
        return true;
    default:
        return false;
    }
}

typedef struct han_char_readings {
    uint16_t ids[HAN_MAX_CHAR_READINGS];
    uint32_t count;
} han_char_readings;

static void han_append_reading_id(han_char_readings *out, uint16_t id) {
    if (id == 0u || out->count >= HAN_MAX_CHAR_READINGS) {
        return;
    }
    for (uint32_t i = 0; i < out->count; ++i) {
        if (out->ids[i] == id) {
            return;
        }
    }
    out->ids[out->count++] = id;
}

static void han_collect_reading_list(const fold_tables *t, const fold_han_reading_list *rl, han_char_readings *out) {
    for (uint32_t i = 0; i < rl->count; ++i) {
        uint32_t idx = rl->offset + i;
        if (idx < t->han_reading_ids.count) {
            han_append_reading_id(out, fold_read_u16(t->han_reading_ids.data, (size_t)idx * 2u));
        }
    }
}

static void han_resolve_char_readings(const fold_tables *t, uint32_t cp, uint32_t simp_cp, han_char_readings *out) {
    out->count = 0;
    fold_han_reading_list own_rl;
    bool own_has_list = fold_internal_han_reading_list(t, cp, &own_rl);
    uint16_t own_def = 0;
    if (own_has_list) {
        han_collect_reading_list(t, &own_rl, out);
        if (out->count > 0u) {
            own_def = out->ids[0];
        }
    } else {
        own_def = fold_internal_han_pinyin_id(t, cp);
        han_append_reading_id(out, own_def);
    }

    if (simp_cp == cp) {
        return;
    }
    fold_han_reading_list simp_rl;
    bool simp_has_list = fold_internal_han_reading_list(t, simp_cp, &simp_rl);
    uint16_t simp_def = 0;
    if (simp_has_list && simp_rl.count > 0u && simp_rl.offset < t->han_reading_ids.count) {
        simp_def = fold_read_u16(t->han_reading_ids.data, (size_t)simp_rl.offset * 2u);
    } else {
        simp_def = fold_internal_han_pinyin_id(t, simp_cp);
    }
    if (own_has_list && own_def == simp_def) {
        return;
    }
    if (simp_has_list) {
        han_collect_reading_list(t, &simp_rl, out);
    }
    han_append_reading_id(out, fold_internal_han_pinyin_id(t, simp_cp));
}

static bool han_char_has_reading(const fold_tables *t, uint32_t cp, uint32_t simp_cp) {
    han_char_readings r;
    han_resolve_char_readings(t, cp, simp_cp, &r);
    return r.count > 0u;
}

typedef struct zh_segment {
    fold_word word;
    bool has_word;
    size_t first;
    size_t length;
} zh_segment;

typedef struct zh_run {
    const fold_unit *u;
    const uint32_t *cps;
    const uint32_t *simp_cps;
    size_t n;
    size_t run_start;
    bool erhua_mode;
} zh_run;

typedef struct zh_span_option {
    bool use_forward;
    uint8_t *choices;
    size_t choice_len;
    fold_out rendered;
} zh_span_option;

typedef struct zh_span_state {
    const fold_ctx *ctx;
    const zh_run *run;
    const zh_segment *fwd;
    size_t fwd_len;
    const zh_segment *bwd;
    size_t bwd_len;
    zh_span_option options[PINYIN_MAX_SPAN_OPTIONS];
    size_t option_count;
    bool forward_added;
    bool failed;
} zh_span_state;

typedef struct space_mark {
    bool added;
    size_t text_pos;
    size_t idx_pos;
} space_mark;

static space_mark begin_token_space(const fold_ctx *ctx, fold_out *out, size_t run_start, uint32_t src) {
    space_mark mark = {0};
    if (ctx->token_spaces && out->len > run_start && out->text[out->len - 1] != ' ') {
        mark.added = true;
        mark.text_pos = out->len;
        mark.idx_pos = out->idx_len;
        fold_internal_out_put_cp(out, ' ', src);
    }
    return mark;
}

static void end_token_space(fold_out *out, space_mark mark) {
    if (mark.added && out->len == mark.text_pos + 1) {
        out->len = mark.text_pos;
        if (out->with_index) {
            out->idx_len = mark.idx_pos;
        }
    }
}

static bool zh_is_erhua_seg(const fold_tables *t, const zh_segment *segs, size_t i, const uint32_t *cps,
                            const uint32_t *simp_cps) {
    const zh_segment *seg = &segs[i];
    if (seg->first == 0 || seg->length != 1u || seg->has_word) {
        return false;
    }
    if (!is_erhua_cp(cps[seg->first])) {
        return false;
    }
    size_t prev = seg->first - 1u;
    if (is_erhua_cp(cps[prev])) {
        return false;
    }
    if (i > 0 && segs[i - 1u].has_word) {
        return true;
    }
    return han_char_has_reading(t, cps[prev], simp_cps[prev]);
}

static bool zh_find_erhua(const fold_tables *t, const zh_segment *segs, size_t count, const uint32_t *cps,
                          const uint32_t *simp_cps, size_t *out_pos) {
    for (size_t i = 0; i < count; ++i) {
        if (zh_is_erhua_seg(t, segs, i, cps, simp_cps)) {
            *out_pos = segs[i].first;
            return true;
        }
    }
    return false;
}

static bool longest_chinese_word(const fold_tables *t, const char *keys, const size_t *offsets, size_t n, size_t first,
                                 fold_word *out_word, size_t *out_len) {
    size_t avail = n - first;
    size_t max_chars = t->chinese_longest < avail ? (size_t)t->chinese_longest : avail;
    for (size_t chars = max_chars; chars >= 1u; --chars) {
        size_t start = offsets[first];
        size_t end = offsets[first + chars];
        if (fold_internal_find_word(t, &t->zh_words, keys + start, end - start, out_word)) {
            *out_len = chars;
            return true;
        }
    }
    return false;
}

static size_t segment_chinese_forward(const fold_tables *t, const char *keys, const size_t *offsets, size_t n,
                                      zh_segment *segs) {
    size_t count = 0;
    for (size_t first = 0; first < n;) {
        fold_word w;
        size_t len = 0;
        if (longest_chinese_word(t, keys, offsets, n, first, &w, &len)) {
            segs[count++] = (zh_segment){.word = w, .has_word = true, .first = first, .length = len};
            first += len;
        } else {
            segs[count++] = (zh_segment){.has_word = false, .first = first, .length = 1};
            ++first;
        }
    }
    return count;
}

static size_t segment_chinese_backward(const fold_tables *t, const char *keys, const size_t *offsets, size_t n,
                                       zh_segment *segs) {
    size_t count = 0;
    for (size_t end = n; end > 0;) {
        size_t max_chars = t->chinese_longest < end ? (size_t)t->chinese_longest : end;
        fold_word match = {0};
        bool found = false;
        size_t len = 0;
        for (size_t chars = max_chars; chars >= 1u; --chars) {
            size_t start = offsets[end - chars];
            size_t finish = offsets[end];
            if (fold_internal_find_word(t, &t->zh_words, keys + start, finish - start, &match)) {
                found = true;
                len = chars;
                break;
            }
        }
        if (found) {
            segs[count++] = (zh_segment){.word = match, .has_word = true, .first = end - len, .length = len};
            end -= len;
        } else {
            segs[count++] = (zh_segment){.has_word = false, .first = end - 1, .length = 1};
            --end;
        }
    }
    for (size_t i = 0; i < count / 2u; ++i) {
        zh_segment tmp = segs[i];
        segs[i] = segs[count - 1 - i];
        segs[count - 1 - i] = tmp;
    }
    return count;
}

static size_t single_char_count(const zh_segment *segs, size_t count) {
    size_t singles = 0;
    for (size_t i = 0; i < count; ++i) {
        if (segs[i].length == 1) {
            ++singles;
        }
    }
    return singles;
}

static size_t function_word_count(const zh_segment *segs, size_t count, const uint32_t *simp_cps) {
    size_t funcs = 0;
    for (size_t i = 0; i < count; ++i) {
        if (segs[i].length == 1 && is_chinese_function_word(simp_cps[segs[i].first])) {
            ++funcs;
        }
    }
    return funcs;
}

static bool same_segment(const zh_segment *a, const zh_segment *b) {
    return a->first == b->first && a->length == b->length;
}

static void emit_chinese_segment(const fold_ctx *ctx, const zh_run *run, const zh_segment *seg, uint8_t choice,
                                 bool is_erhua, fold_out *out) {
    const fold_tables *t = ctx->tables;
    if (seg->has_word) {
        size_t m = 0;
        fold_str_view reading = fold_pool_view(t, choice != 0u ? seg->word.alternate : seg->word.value);
        size_t pos = 0;
        for (;;) {
            const char *space = pos < reading.len ? memchr(reading.data + pos, ' ', reading.len - pos) : NULL;
            size_t next = space != NULL ? (size_t)(space - reading.data) : reading.len;
            size_t syl_len = next - pos;
            size_t idx = seg->first + (m < seg->length - 1 ? m : seg->length - 1);
            uint32_t src = run->u[idx].src;
            space_mark mark = begin_token_space(ctx, out, run->run_start, src);
            fold_internal_out_put_bytes(out, reading.data + pos, syl_len, src);
            end_token_space(out, mark);
            ++m;
            if (space == NULL) {
                break;
            }
            pos = next + 1;
        }
        return;
    }

    size_t j = seg->first;
    if (is_erhua && run->erhua_mode && choice == 0u && out->len > run->run_start && out->text[out->len - 1] != ' ') {
        fold_internal_out_put_bytes(out, "r", 1u, run->u[j].src);
        return;
    }

    han_char_readings readings;
    han_resolve_char_readings(t, run->cps[j], run->simp_cps[j], &readings);
    uint16_t pinyin_id = 0;
    if (readings.count > 0u) {
        uint32_t pick = (uint32_t)choice < readings.count ? (uint32_t)choice : 0u;
        pinyin_id = readings.ids[pick];
    }
    space_mark mark = begin_token_space(ctx, out, run->run_start, run->u[j].src);
    if (pinyin_id > 0u && pinyin_id < t->pinyin.count) {
        fold_str py = fold_read_u32(t->pinyin.data, (size_t)pinyin_id * 4u);
        fold_internal_out_put_str(out, t, py, run->u[j].src);
    } else {
        emit_surface(t, run->cps[j], run->u[j].src, out);
    }
    end_token_space(out, mark);
}

static void emit_chinese_span(const fold_ctx *ctx, const zh_run *run, const zh_segment *segs, size_t count,
                              const uint8_t *choices, fold_out *out) {
    const fold_tables *t = ctx->tables;
    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        const zh_segment *seg = &segs[i];
        uint8_t choice = 0;
        bool poly = seg->has_word && (seg->word.alternate & 0xFFu) != 0u;
        if (!seg->has_word) {
            han_char_readings readings;
            han_resolve_char_readings(t, run->cps[seg->first], run->simp_cps[seg->first], &readings);
            poly = readings.count > 1u;
        }
        if (poly) {
            choice = choices[pos++];
        }
        bool is_erhua = zh_is_erhua_seg(t, segs, i, run->cps, run->simp_cps);
        emit_chinese_segment(ctx, run, seg, choice, is_erhua, out);
    }
}

static void emit_segment_with_plan(const fold_ctx *ctx, const zh_run *run, const zh_segment *seg, bool is_erhua,
                                   fold_out *out) {
    const fold_tables *t = ctx->tables;
    uint8_t choice = 0;
    if (seg->has_word) {
        if ((seg->word.alternate & 0xFFu) != 0u && ctx->pinyin != NULL) {
            fold_internal_plan_position(ctx->pinyin, 2u, run->u[seg->first].src, 0u);
            if (!ctx->pinyin->counting) {
                choice = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
            }
        }
    } else if (ctx->pinyin != NULL) {
        han_char_readings readings;
        han_resolve_char_readings(t, run->cps[seg->first], run->simp_cps[seg->first], &readings);
        if (readings.count > 1u) {
            fold_internal_plan_position(ctx->pinyin, readings.count, run->u[seg->first].src, 0u);
            if (!ctx->pinyin->counting) {
                choice = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
            }
        }
    }
    if (ctx->pinyin == NULL || !ctx->pinyin->counting) {
        emit_chinese_segment(ctx, run, seg, choice, is_erhua, out);
    }
}

static size_t collect_span_radices(const fold_tables *t, const zh_run *run, const zh_segment *segs, size_t count,
                                   uint32_t *radices) {
    size_t rlen = 0;
    for (size_t i = 0; i < count; ++i) {
        const zh_segment *seg = &segs[i];
        if (seg->has_word) {
            if ((seg->word.alternate & 0xFFu) != 0u) {
                radices[rlen++] = 2u;
            }
        } else {
            han_char_readings readings;
            han_resolve_char_readings(t, run->cps[seg->first], run->simp_cps[seg->first], &readings);
            if (readings.count > 1u) {
                radices[rlen++] = readings.count;
            }
        }
    }
    return rlen;
}

static bool span_add_option(zh_span_state *st, bool use_forward, const uint8_t *choice, size_t choice_len) {
    if (st->failed || st->option_count >= PINYIN_MAX_SPAN_OPTIONS) {
        return false;
    }
    const zh_segment *segs = use_forward ? st->fwd : st->bwd;
    size_t seg_count = use_forward ? st->fwd_len : st->bwd_len;
    zh_run probe_run = *st->run;
    probe_run.run_start = 0u;
    probe_run.erhua_mode = false;
    fold_out probe;
    fold_internal_out_init(&probe, st->ctx->alloc, false, seg_count * 8u);
    emit_chinese_span(st->ctx, &probe_run, segs, seg_count, choice, &probe);
    if (probe.status != FOLD_OK) {
        fold_internal_out_deinit(&probe);
        st->failed = true;
        return false;
    }
    for (size_t i = 0; i < st->option_count; ++i) {
        const fold_out *prev = &st->options[i].rendered;
        if (prev->len == probe.len && (probe.len == 0 || memcmp(prev->text, probe.text, probe.len) == 0)) {
            fold_internal_out_deinit(&probe);
            return st->option_count < PINYIN_MAX_SPAN_OPTIONS;
        }
    }
    uint8_t *saved_choices = NULL;
    if (choice_len > 0) {
        saved_choices = fold_internal_alloc(st->ctx->alloc, choice_len, 1);
        if (saved_choices == NULL) {
            fold_internal_out_deinit(&probe);
            st->failed = true;
            return false;
        }
        memcpy(saved_choices, choice, choice_len);
    }
    st->options[st->option_count++] = (zh_span_option){
        .use_forward = use_forward,
        .choices = saved_choices,
        .choice_len = choice_len,
        .rendered = probe,
    };
    if (use_forward) {
        st->forward_added = true;
    }
    return st->option_count < PINYIN_MAX_SPAN_OPTIONS;
}

static void span_emit_uniform(zh_span_state *st, bool use_forward, const uint32_t *radices, size_t rlen,
                              uint8_t *choice) {
    if (rlen > 0) {
        memset(choice, 0, rlen);
    }
    if (!span_add_option(st, use_forward, choice, rlen) || rlen == 0) {
        return;
    }
    uint32_t max_radix = 1u;
    for (size_t i = 0; i < rlen; ++i) {
        if (radices[i] > max_radix) {
            max_radix = radices[i];
        }
    }
    for (uint32_t k = 1u; k < max_radix; ++k) {
        for (size_t i = 0; i < rlen; ++i) {
            choice[i] = k < radices[i] ? (uint8_t)k : 0u;
        }
        if (!span_add_option(st, use_forward, choice, rlen)) {
            return;
        }
    }
}

static void span_emit_weighted(zh_span_state *st, bool use_forward, const uint32_t *radices, size_t rlen,
                               uint8_t *choice, uint32_t *phase) {
    if (rlen == 0) {
        return;
    }
    int attempts = 0;
    bool keep_going = true;
    for (size_t weight = 1; weight <= rlen && keep_going && attempts < PINYIN_MAX_WEIGHTED_ATTEMPTS; ++weight) {
        memset(choice, 0, rlen);
        size_t at = 0;
        size_t rem = weight;
        phase[0] = 1u;
        for (;;) {
            if (!keep_going || attempts >= PINYIN_MAX_WEIGHTED_ATTEMPTS) {
                break;
            }
            if (at == rlen) {
                if (rem == 0) {
                    ++attempts;
                    keep_going = span_add_option(st, use_forward, choice, rlen);
                }
                if (at == 0) {
                    break;
                }
                --at;
                if (choice[at] != 0u) {
                    choice[at] = 0u;
                    ++rem;
                }
                continue;
            }
            if (rlen - at < rem) {
                if (at == 0) {
                    break;
                }
                --at;
                if (choice[at] != 0u) {
                    choice[at] = 0u;
                    ++rem;
                }
                continue;
            }
            uint32_t p = phase[at];
            if (rem > 0 && p < radices[at]) {
                choice[at] = (uint8_t)p;
                phase[at] = p + 1u;
                --rem;
                ++at;
                if (at < rlen) {
                    phase[at] = rem > 0 ? 1u : radices[at];
                }
                continue;
            }
            if (p <= radices[at]) {
                choice[at] = 0u;
                phase[at] = radices[at] + 1u;
                ++at;
                if (at < rlen) {
                    phase[at] = rem > 0 ? 1u : radices[at];
                }
                continue;
            }
            if (at == 0) {
                break;
            }
            --at;
            if (choice[at] != 0u) {
                choice[at] = 0u;
                ++rem;
            }
        }
    }
}

static void resolve_tied_span(const fold_ctx *ctx, const zh_run *run, const zh_segment *fwd, size_t fwd_len,
                              const zh_segment *bwd, size_t bwd_len, fold_out *out) {
    size_t max_segs = fwd_len > bwd_len ? fwd_len : bwd_len;
    uint32_t rad_stack[HAN_STACK_CAP * 2];
    uint32_t phase_stack[HAN_STACK_CAP];
    uint8_t choice_stack[HAN_STACK_CAP];
    uint32_t *b_rad = rad_stack;
    uint32_t *f_rad = rad_stack + HAN_STACK_CAP;
    uint32_t *phase = phase_stack;
    uint8_t *choice = choice_stack;
    size_t scratch_bytes = 0;
    size_t choice_bytes = 0;

    if (max_segs > HAN_STACK_CAP) {
        if (max_segs > SIZE_MAX / (3u * sizeof(uint32_t))) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        scratch_bytes = max_segs * 3u * sizeof(uint32_t);
        choice_bytes = max_segs;
        b_rad = fold_internal_alloc(ctx->alloc, scratch_bytes, alignof(uint32_t));
        choice = fold_internal_alloc(ctx->alloc, choice_bytes, 1);
        if (b_rad == NULL || choice == NULL) {
            if (b_rad != NULL) {
                fold_internal_free(ctx->alloc, b_rad, scratch_bytes, alignof(uint32_t));
            }
            if (choice != NULL) {
                fold_internal_free(ctx->alloc, choice, choice_bytes, 1);
            }
            out->status = FOLD_NO_MEMORY;
            return;
        }
        f_rad = b_rad + max_segs;
        phase = b_rad + 2u * max_segs;
    }

    size_t b_rlen = collect_span_radices(ctx->tables, run, bwd, bwd_len, b_rad);
    size_t f_rlen = collect_span_radices(ctx->tables, run, fwd, fwd_len, f_rad);

    zh_span_state st = {
        .ctx = ctx,
        .run = run,
        .fwd = fwd,
        .fwd_len = fwd_len,
        .bwd = bwd,
        .bwd_len = bwd_len,
    };
    span_emit_uniform(&st, false, b_rad, b_rlen, choice);
    span_emit_weighted(&st, false, b_rad, b_rlen, choice, phase);
    uint32_t primary_count = (uint32_t)st.option_count;
    if (!st.failed && st.option_count < PINYIN_MAX_SPAN_OPTIONS) {
        span_emit_uniform(&st, true, f_rad, f_rlen, choice);
    }
    if (!st.failed && st.option_count < PINYIN_MAX_SPAN_OPTIONS) {
        span_emit_weighted(&st, true, f_rad, f_rlen, choice, phase);
    }

    if (st.failed) {
        out->status = FOLD_NO_MEMORY;
    } else if (!st.forward_added) {
        for (size_t k = 0; k < bwd_len; ++k) {
            bool is_erhua = zh_is_erhua_seg(ctx->tables, bwd, k, run->cps, run->simp_cps);
            emit_segment_with_plan(ctx, run, &bwd[k], is_erhua, out);
        }
    } else {
        fold_internal_plan_position(ctx->pinyin, (uint32_t)st.option_count, run->u[bwd[0].first].src, primary_count);
        if (!ctx->pinyin->counting) {
            uint8_t pick = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
            const zh_span_option *sel = &st.options[pick];
            const zh_segment *segs = sel->use_forward ? fwd : bwd;
            size_t seg_count = sel->use_forward ? fwd_len : bwd_len;
            emit_chinese_span(ctx, run, segs, seg_count, sel->choices, out);
        }
    }

    for (size_t i = 0; i < st.option_count; ++i) {
        if (st.options[i].choices != NULL) {
            fold_internal_free(ctx->alloc, st.options[i].choices, st.options[i].choice_len, 1);
        }
        fold_internal_out_deinit(&st.options[i].rendered);
    }
    if (scratch_bytes > 0) {
        fold_internal_free(ctx->alloc, b_rad, scratch_bytes, alignof(uint32_t));
        fold_internal_free(ctx->alloc, choice, choice_bytes, 1);
    }
}

static void emit_chinese_tied(const fold_ctx *ctx, const zh_run *run, const zh_segment *fwd, size_t fwd_len,
                              const zh_segment *bwd, size_t bwd_len, fold_out *out) {
    if (ctx->pinyin == NULL || !ctx->pinyin->expand_tied) {
        if (ctx->pinyin != NULL && ctx->pinyin->counting && !ctx->pinyin->has_tied_span) {
            for (size_t i = 0; i < bwd_len; ++i) {
                if (!same_segment(&fwd[i], &bwd[i])) {
                    ctx->pinyin->has_tied_span = true;
                    break;
                }
            }
        }
        for (size_t i = 0; i < bwd_len; ++i) {
            bool is_erhua = zh_is_erhua_seg(ctx->tables, bwd, i, run->cps, run->simp_cps);
            emit_segment_with_plan(ctx, run, &bwd[i], is_erhua, out);
        }
        return;
    }

    for (size_t fi = 0, bi = 0; fi < fwd_len && bi < bwd_len;) {
        if (same_segment(&fwd[fi], &bwd[bi])) {
            bool is_erhua = zh_is_erhua_seg(ctx->tables, bwd, bi, run->cps, run->simp_cps);
            emit_segment_with_plan(ctx, run, &bwd[bi], is_erhua, out);
            ++fi;
            ++bi;
            continue;
        }
        size_t f_end = fi + 1;
        size_t b_end = bi + 1;
        while (fwd[f_end - 1].first + fwd[f_end - 1].length != bwd[b_end - 1].first + bwd[b_end - 1].length) {
            if (fwd[f_end - 1].first + fwd[f_end - 1].length < bwd[b_end - 1].first + bwd[b_end - 1].length) {
                ++f_end;
            } else {
                ++b_end;
            }
        }
        resolve_tied_span(ctx, run, fwd + fi, f_end - fi, bwd + bi, b_end - bi, out);
        fi = f_end;
        bi = b_end;
    }
}

static void emit_chinese_plan_run(const fold_ctx *ctx, zh_run *run, const zh_segment *fwd, size_t fwd_len,
                                  const zh_segment *bwd, size_t bwd_len, fold_out *out) {
    const fold_tables *t = ctx->tables;
    size_t fwd_singles = single_char_count(fwd, fwd_len);
    size_t bwd_singles = single_char_count(bwd, bwd_len);
    size_t fwd_funcs = function_word_count(fwd, fwd_len, run->simp_cps);
    size_t bwd_funcs = function_word_count(bwd, bwd_len, run->simp_cps);

    bool tied = fwd_len == bwd_len && fwd_singles == bwd_singles && fwd_funcs == bwd_funcs;
    bool choose_fwd =
        fwd_len < bwd_len ||
        (fwd_len == bwd_len && (fwd_singles < bwd_singles || (fwd_singles == bwd_singles && fwd_funcs > bwd_funcs)));

    size_t erhua_pos = 0;
    bool has_erhua = false;
    if (!tied) {
        const zh_segment *segs = choose_fwd ? fwd : bwd;
        size_t seg_count = choose_fwd ? fwd_len : bwd_len;
        has_erhua = zh_find_erhua(t, segs, seg_count, run->cps, run->simp_cps, &erhua_pos);
    } else if (ctx->pinyin != NULL && ctx->pinyin->expand_tied) {
        has_erhua = zh_find_erhua(t, bwd, bwd_len, run->cps, run->simp_cps, &erhua_pos) ||
                    zh_find_erhua(t, fwd, fwd_len, run->cps, run->simp_cps, &erhua_pos);
    } else {
        has_erhua = zh_find_erhua(t, bwd, bwd_len, run->cps, run->simp_cps, &erhua_pos);
    }

    if (has_erhua && ctx->pinyin != NULL) {
        fold_internal_plan_position(ctx->pinyin, 2u, run->u[erhua_pos].src, 0u);
        if (!ctx->pinyin->counting) {
            run->erhua_mode = fold_internal_plan_choice(ctx->pinyin, ctx->variant) != 0u;
        }
    }

    if (!tied) {
        const zh_segment *segs = choose_fwd ? fwd : bwd;
        size_t seg_count = choose_fwd ? fwd_len : bwd_len;
        for (size_t i = 0; i < seg_count; ++i) {
            bool is_erhua = zh_is_erhua_seg(t, segs, i, run->cps, run->simp_cps);
            emit_segment_with_plan(ctx, run, &segs[i], is_erhua, out);
        }
    } else {
        emit_chinese_tied(ctx, run, fwd, fwd_len, bwd, bwd_len, out);
    }
}

static void fold_chinese_han(const fold_ctx *ctx, const fold_unit *u, size_t n, const uint32_t *cps, size_t run_start,
                             fold_out *out) {
    const fold_tables *t = ctx->tables;
    uint32_t simp_stack[HAN_STACK_CAP];
    char key_stack[HAN_STACK_CAP * 4];
    size_t off_stack[HAN_STACK_CAP + 1];
    zh_segment seg_stack[HAN_STACK_CAP * 2];

    uint32_t *simp_cps = simp_stack;
    char *keys = key_stack;
    size_t *offsets = off_stack;
    zh_segment *fwd = seg_stack;
    zh_segment *bwd = seg_stack + HAN_STACK_CAP;

    size_t simp_bytes = 0;
    size_t key_bytes = 0;
    size_t off_bytes = 0;
    size_t seg_bytes = 0;
    if (n > HAN_STACK_CAP) {
        if (n > SIZE_MAX / (2u * sizeof(zh_segment)) || n + 1u > SIZE_MAX / sizeof(size_t) || n > SIZE_MAX / 4u) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        simp_bytes = n * sizeof(uint32_t);
        key_bytes = n * 4u;
        off_bytes = (n + 1u) * sizeof(size_t);
        seg_bytes = n * 2u * sizeof(zh_segment);
        simp_cps = fold_internal_alloc(ctx->alloc, simp_bytes, alignof(uint32_t));
        keys = fold_internal_alloc(ctx->alloc, key_bytes, 1);
        offsets = fold_internal_alloc(ctx->alloc, off_bytes, alignof(size_t));
        fwd = fold_internal_alloc(ctx->alloc, seg_bytes, alignof(zh_segment));
        if (simp_cps == NULL || keys == NULL || offsets == NULL || fwd == NULL) {
            out->status = FOLD_NO_MEMORY;
            goto cleanup;
        }
        bwd = fwd + n;
    }

    size_t key_len = 0;
    for (size_t k = 0; k < n; ++k) {
        offsets[k] = key_len;
        simp_cps[k] = simplified_han(t, cps[k]);
        key_len += fold_internal_encode_utf8(simp_cps[k], keys + key_len);
    }
    offsets[n] = key_len;

    size_t fwd_len = segment_chinese_forward(t, keys, offsets, n, fwd);
    size_t bwd_len = segment_chinese_backward(t, keys, offsets, n, bwd);
    zh_run run = {
        .u = u,
        .cps = cps,
        .simp_cps = simp_cps,
        .n = n,
        .run_start = run_start,
        .erhua_mode = false,
    };
    emit_chinese_plan_run(ctx, &run, fwd, fwd_len, bwd, bwd_len, out);

cleanup:
    if (simp_bytes > 0) {
        if (simp_cps != NULL) {
            fold_internal_free(ctx->alloc, simp_cps, simp_bytes, alignof(uint32_t));
        }
        if (keys != NULL) {
            fold_internal_free(ctx->alloc, keys, key_bytes, 1);
        }
        if (offsets != NULL) {
            fold_internal_free(ctx->alloc, offsets, off_bytes, alignof(size_t));
        }
        if (fwd != NULL) {
            fold_internal_free(ctx->alloc, fwd, seg_bytes, alignof(zh_segment));
        }
    }
}

void fold_internal_han(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    if (style == 1 || style == 2) {
        fold_internal_japanese_run(ctx, u, n, style, out);
        return;
    }
    const fold_tables *t = ctx->tables;
    if (style == 0) {
        for (size_t k = 0; k < n; ++k) {
            if (is_iteration_mark(u[k].cp)) {
                fold_internal_out_put_cp(out, 0x3005u, u[k].src);
            } else {
                emit_surface(t, u[k].cp, u[k].src, out);
            }
        }
        return;
    }

    uint32_t cp_stack[HAN_STACK_CAP] = {0};
    uint32_t *cps = cp_stack;
    size_t cp_bytes = 0;
    if (n > HAN_STACK_CAP) {
        if (n > SIZE_MAX / sizeof *cps) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        cp_bytes = n * sizeof *cps;
        cps = fold_internal_alloc(ctx->alloc, cp_bytes, alignof(uint32_t));
        if (cps == NULL) {
            out->status = FOLD_NO_MEMORY;
            return;
        }
    }
    for (size_t k = 0; k < n; ++k) {
        uint32_t cp = u[k].cp;
        if (is_iteration_mark(cp)) {
            if (k > 0) {
                cp = cps[k - 1];
            } else if (ctx->before != 0u && is_han_entry(fold_internal_entry_for(t, ctx->before))) {
                cp = ctx->before;
            }
        }
        cps[k] = cp;
    }
    fold_chinese_han(ctx, u, n, cps, out->len, out);
    if (cp_bytes > 0) {
        fold_internal_free(ctx->alloc, cps, cp_bytes, alignof(uint32_t));
    }
}

typedef struct ja_keys {
    const uint32_t *cps;
    const uint32_t *var_cps;
    const char *keys;
    const size_t *offsets;
    const char *raw_keys;
    const size_t *raw_off;
    const char *var_keys;
    const size_t *var_off;
    const char *raw_var_keys;
    const size_t *raw_var_off;
    size_t n;
} ja_keys;

static bool is_digit_cp(uint32_t cp) {
    return (cp >= '0' && cp <= '9') || (cp >= 0xFF10u && cp <= 0xFF19u);
}

static bool is_kanji_numeral_cp(uint32_t cp) {
    switch (cp) {
    case 0x4E00u:
    case 0x4E8Cu:
    case 0x4E09u:
    case 0x56DBu:
    case 0x4E94u:
    case 0x516Du:
    case 0x4E03u:
    case 0x516Bu:
    case 0x4E5Du:
    case 0x5341u:
    case 0x767Eu:
    case 0x5343u:
    case 0x4E07u:
    case 0x842Cu:
    case 0x5104u:
    case 0x5146u:
    case 0x96F6u:
    case 0x3007u:
    case 0x5E7Eu:
    case 0x4F55u:
    case 0x6570u:
        return true;
    default:
        return false;
    }
}

static bool is_numeral_before(const fold_ctx *ctx, const uint32_t *cps, size_t j) {
    if (j == 0) {
        return is_digit_cp(ctx->before) || is_kanji_numeral_cp(ctx->before);
    }
    return is_digit_cp(cps[j - 1]) || is_kanji_numeral_cp(cps[j - 1]);
}

static bool is_ja_evidence_cp(uint32_t cp) {
    return is_iteration_mark(cp) || cp == 0x3006u || cp == 0x303Cu || cp == 0x30F5u || cp == 0x30F6u;
}

static bool is_ke_counter_head(uint32_t cp) {
    switch (cp) {
    case 0x6708u:
    case 0x5E74u:
    case 0x56FDu:
    case 0x570Bu:
    case 0x6240u:
    case 0x6761u:
    case 0x689Du:
    case 0x6751u:
    case 0x5E97u:
        return true;
    default:
        return false;
    }
}

static bool ja_normalize_variants(const fold_tables *t, const uint32_t *cps, size_t n, uint32_t *modern_cps) {
    bool changed = false;
    for (size_t i = 0; i < n; ++i) {
        uint32_t mapped = fold_internal_ja_variant(t, cps[i]);
        if (mapped != 0u && mapped != cps[i]) {
            modern_cps[i] = mapped;
            changed = true;
        } else {
            modern_cps[i] = cps[i];
        }
    }
    return changed;
}

static bool ja_lookup_kanji(const fold_tables *t, uint32_t cp, fold_ja_kanji *out) {
    if (fold_internal_ja_kanji(t, cp, out)) {
        return true;
    }
    uint32_t mapped = fold_internal_ja_variant(t, cp);
    if (mapped != 0u && mapped != cp) {
        return fold_internal_ja_kanji(t, mapped, out);
    }
    return false;
}

static size_t ja_decode_kana_str(const fold_tables *t, fold_str reading_str, uint32_t *cps, size_t cap) {
    fold_str_view view = fold_pool_view(t, reading_str);
    size_t count = 0;
    size_t pos = 0;
    while (pos < view.len && count < cap) {
        uint32_t cp = 0;
        size_t consumed = fold_internal_decode_utf8(view.data, view.len, pos, &cp);
        if (consumed == 0) {
            break;
        }
        cps[count++] = cp;
        pos += consumed;
    }
    return count;
}

static void emit_kana_cps(const fold_ctx *ctx, const uint32_t *cps, size_t count, const fold_unit *u, size_t start_idx,
                          size_t span_len, int style, fold_out *out) {
    if (count == 0) {
        return;
    }
    const fold_tables *t = ctx->tables;
    fold_unit kana[KANA_READING_CAP];
    size_t capped = count < KANA_READING_CAP ? count : KANA_READING_CAP;
    for (size_t r = 0; r < capped; ++r) {
        size_t src_idx = start_idx + ((2u * r + 1u) * span_len) / (2u * capped);
        kana[r] = (fold_unit){
            .cp = cps[r],
            .entry = fold_internal_entry_for(t, cps[r]),
            .src = u[src_idx].src,
        };
    }
    fold_internal_kana(ctx, kana, capped, style, out);
}

static void emit_kana_reading(const fold_ctx *ctx, fold_str reading_str, const fold_unit *u, size_t start_idx,
                              size_t span_len, int style, fold_out *out) {
    uint32_t cps[KANA_READING_CAP];
    size_t count = ja_decode_kana_str(ctx->tables, reading_str, cps, KANA_READING_CAP);
    emit_kana_cps(ctx, cps, count, u, start_idx, span_len, style, out);
}

static bool ja_find_word_at_len(const fold_tables *t, const fold_section *sec, const ja_keys *jk, size_t j, size_t len,
                                bool use_raw, fold_word *out_word) {
    if (sec->count == 0u) {
        return false;
    }
    if (use_raw && jk->raw_keys != NULL) {
        size_t s = jk->raw_off[j];
        size_t e = jk->raw_off[j + len];
        if (fold_internal_find_word(t, sec, jk->raw_keys + s, e - s, out_word)) {
            return true;
        }
    }
    size_t s = jk->offsets[j];
    size_t e = jk->offsets[j + len];
    if (fold_internal_find_word(t, sec, jk->keys + s, e - s, out_word)) {
        return true;
    }
    if (use_raw && jk->raw_var_keys != NULL) {
        size_t vs = jk->raw_var_off[j];
        size_t ve = jk->raw_var_off[j + len];
        if (fold_internal_find_word(t, sec, jk->raw_var_keys + vs, ve - vs, out_word)) {
            return true;
        }
    }
    if (jk->var_keys != NULL) {
        size_t vs = jk->var_off[j];
        size_t ve = jk->var_off[j + len];
        if (fold_internal_find_word(t, sec, jk->var_keys + vs, ve - vs, out_word)) {
            return true;
        }
    }
    return false;
}

static bool ja_match_piece_exact(const fold_tables *t, const ja_keys *jk, size_t j, size_t len, bool allow_cnt1,
                                 bool prefer_cnt, bool use_raw, fold_word *out_word) {
    bool try_cnt = t->ja_counters.count > 0u && len <= (size_t)t->japanese_counter_longest && (len >= 2u || allow_cnt1);
    if (prefer_cnt && try_cnt && ja_find_word_at_len(t, &t->ja_counters, jk, j, len, use_raw, out_word)) {
        return true;
    }
    if (t->ja_words.count > 0u && len <= (size_t)t->japanese_word_longest &&
        ja_find_word_at_len(t, &t->ja_words, jk, j, len, use_raw, out_word)) {
        return true;
    }
    if (t->ja_names.count > 0u && len <= (size_t)t->japanese_name_longest &&
        ja_find_word_at_len(t, &t->ja_names, jk, j, len, use_raw, out_word)) {
        return true;
    }
    if (!prefer_cnt && try_cnt && ja_find_word_at_len(t, &t->ja_counters, jk, j, len, use_raw, out_word)) {
        return true;
    }
    return false;
}

static uint32_t ja_max_dict_len(const fold_tables *t) {
    uint32_t m = t->japanese_word_longest;
    if (t->japanese_name_longest > m) {
        m = t->japanese_name_longest;
    }
    if (t->japanese_counter_longest > m) {
        m = t->japanese_counter_longest;
    }
    return m;
}

static bool ja_find_longest_entry(const fold_ctx *ctx, const ja_keys *jk, size_t j, bool use_raw, fold_word *out_word,
                                  size_t *out_len) {
    const fold_tables *t = ctx->tables;
    uint32_t max_dict = ja_max_dict_len(t);
    if (max_dict == 0u) {
        return false;
    }
    size_t avail = jk->n - j;
    size_t max_len = max_dict < avail ? (size_t)max_dict : avail;
    bool num_before = is_numeral_before(ctx, jk->cps, j);
    for (size_t len = max_len; len >= 1u; --len) {
        if (ja_match_piece_exact(t, jk, j, len, num_before, num_before, use_raw, out_word)) {
            *out_len = len;
            return true;
        }
    }
    return false;
}

typedef struct ja_oku_match {
    fold_ja_okurigana entry;
    size_t stem_len;
    size_t fixed_chars;
    size_t absorb_infl;
    size_t score_chars;
    bool is_raw;
} ja_oku_match;

static bool is_v1_continuation(uint32_t h) {
    switch (h) {
    case 0x308Bu:
    case 0x308Cu:
    case 0x3088u:
    case 0x3089u:
    case 0x3055u:
    case 0x3066u:
    case 0x305Fu:
    case 0x306Au:
    case 0x307Eu:
    case 0x305Au:
    case 0x306Cu:
    case 0x308Du:
        return true;
    default:
        return false;
    }
}

static bool ja_match_adji(const uint32_t *hira, size_t avail, size_t pos, size_t *out_match, size_t *out_absorb) {
    if (pos >= avail) {
        return false;
    }
    uint32_t h = hira[pos];
    if (h == 0x3044u || h == 0x304Fu || h == 0x3055u || h == 0x307Fu || h == 0x3052u) {
        *out_match = 1u;
        *out_absorb = 1u;
        return true;
    }
    if (h == 0x3051u) {
        *out_match = 1u;
        bool kereba = pos + 2u < avail && hira[pos + 1u] == 0x308Cu && hira[pos + 2u] == 0x3070u;
        *out_absorb = kereba ? 0u : 1u;
        return true;
    }
    if (h == 0x304Bu && pos + 1u < avail && (hira[pos + 1u] == 0x3063u || hira[pos + 1u] == 0x308Cu)) {
        *out_match = 2u;
        *out_absorb = 2u;
        return true;
    }
    if (h == 0x305Du && pos + 1u < avail && hira[pos + 1u] == 0x3046u) {
        *out_match = 2u;
        *out_absorb = 2u;
        return true;
    }
    return false;
}

static bool ja_match_godan_single(fold_ja_verb_class vc, uint32_t h) {
    switch (vc) {
    case FOLD_JA_VERB_V5K:
        return h == 0x304Fu || h == 0x304Du || h == 0x304Bu || h == 0x3051u || h == 0x3053u;
    case FOLD_JA_VERB_V5K_S:
        return h == 0x304Fu || h == 0x304Du || h == 0x304Bu || h == 0x3051u || h == 0x3053u || h == 0x3063u;
    case FOLD_JA_VERB_V5G:
        return h == 0x3050u || h == 0x304Eu || h == 0x304Cu || h == 0x3052u || h == 0x3054u;
    case FOLD_JA_VERB_V5S:
        return h == 0x3059u || h == 0x3057u || h == 0x3055u || h == 0x305Bu || h == 0x305Du;
    case FOLD_JA_VERB_V5T:
        return h == 0x3064u || h == 0x3061u || h == 0x305Fu || h == 0x3066u || h == 0x3068u || h == 0x3063u;
    case FOLD_JA_VERB_V5N:
        return h == 0x306Cu || h == 0x306Bu || h == 0x306Au || h == 0x306Du || h == 0x306Eu || h == 0x3093u;
    case FOLD_JA_VERB_V5B:
        return h == 0x3076u || h == 0x3073u || h == 0x3070u || h == 0x3079u || h == 0x307Cu || h == 0x3093u;
    case FOLD_JA_VERB_V5M:
        return h == 0x3080u || h == 0x307Fu || h == 0x307Eu || h == 0x3081u || h == 0x3082u || h == 0x3093u;
    case FOLD_JA_VERB_V5R:
        return h == 0x308Bu || h == 0x308Au || h == 0x3089u || h == 0x308Cu || h == 0x308Du || h == 0x3063u;
    case FOLD_JA_VERB_V5U:
        return h == 0x3046u || h == 0x3044u || h == 0x308Fu || h == 0x3048u || h == 0x304Au || h == 0x3063u;
    case FOLD_JA_VERB_RAW:
    case FOLD_JA_VERB_V1:
    case FOLD_JA_VERB_ADJI:
        return false;
    }
    return false;
}

static bool ja_match_verb_inflection(fold_ja_verb_class vc, bool has_fixed, const uint32_t *hira, size_t avail,
                                     size_t pos, size_t *out_match, size_t *out_absorb) {
    if (vc == FOLD_JA_VERB_V1) {
        if (has_fixed) {
            *out_match = (pos < avail && is_v1_continuation(hira[pos])) ? 1u : 0u;
            *out_absorb = 0u;
            return true;
        }
        if (pos < avail && is_v1_continuation(hira[pos])) {
            *out_match = 1u;
            *out_absorb = 0u;
            return true;
        }
        return false;
    }
    if (vc == FOLD_JA_VERB_ADJI) {
        return ja_match_adji(hira, avail, pos, out_match, out_absorb);
    }
    if (pos >= avail) {
        return false;
    }
    uint32_t h = hira[pos];
    if (ja_match_godan_single(vc, h)) {
        *out_match = 1u;
        *out_absorb = 1u;
        return true;
    }
    if (vc == FOLD_JA_VERB_V5K && h == 0x3044u && pos + 1u < avail) {
        uint32_t nxt = hira[pos + 1u];
        if (nxt == 0x3066u || nxt == 0x305Fu || nxt == 0x3061u) {
            *out_match = 2u;
            *out_absorb = 1u;
            return true;
        }
    }
    if (vc == FOLD_JA_VERB_V5G && h == 0x3044u && pos + 1u < avail) {
        uint32_t nxt = hira[pos + 1u];
        if (nxt == 0x3067u || nxt == 0x3060u) {
            *out_match = 2u;
            *out_absorb = 1u;
            return true;
        }
    }
    return false;
}

static bool ja_oku_find_char_index(const size_t *oku_off, size_t oku_avail, size_t target_bytes, size_t *out_chars) {
    for (size_t c = 0; c <= oku_avail; ++c) {
        if (oku_off[c] == target_bytes) {
            *out_chars = c;
            return true;
        }
    }
    return false;
}

static bool ja_scan_oku_stem(const fold_tables *t, const char *stem_ptr, size_t stem_bytes, size_t slen,
                             const char *oku_buf, const size_t *oku_off, const uint32_t *oku_hira, size_t oku_avail,
                             ja_oku_match *best, bool *has_best) {
    uint32_t begin = 0;
    uint32_t end = 0;
    if (!fold_internal_ja_okurigana_range(t, stem_ptr, stem_bytes, &begin, &end)) {
        return false;
    }
    size_t oku_bytes = oku_off[oku_avail];
    bool matched_any = false;
    for (uint32_t idx = begin; idx < end; ++idx) {
        fold_ja_okurigana entry;
        fold_internal_ja_okurigana_at(t, idx, &entry);
        fold_str_view ov = fold_pool_view(t, entry.okurigana);
        ja_oku_match cand = {0};
        if (entry.verb_class == FOLD_JA_VERB_RAW) {
            size_t olen = 0;
            if (ov.len == 0 || ov.len > oku_bytes || memcmp(oku_buf, ov.data, ov.len) != 0 ||
                !ja_oku_find_char_index(oku_off, oku_avail, ov.len, &olen)) {
                continue;
            }
            cand = (ja_oku_match){
                .entry = entry,
                .stem_len = slen,
                .fixed_chars = olen,
                .absorb_infl = 0u,
                .score_chars = slen + olen,
                .is_raw = true,
            };
        } else {
            if (ov.len < 3u) {
                continue;
            }
            size_t fixed_len = ov.len - 3u;
            size_t fixed_chars = 0;
            if (fixed_len > oku_bytes || (fixed_len > 0 && memcmp(oku_buf, ov.data, fixed_len) != 0) ||
                !ja_oku_find_char_index(oku_off, oku_avail, fixed_len, &fixed_chars)) {
                continue;
            }
            size_t match_chars = 0;
            size_t absorb_infl = 0;
            if (!ja_match_verb_inflection((fold_ja_verb_class)entry.verb_class, fixed_len > 0, oku_hira, oku_avail,
                                          fixed_chars, &match_chars, &absorb_infl)) {
                continue;
            }
            cand = (ja_oku_match){
                .entry = entry,
                .stem_len = slen,
                .fixed_chars = fixed_chars,
                .absorb_infl = absorb_infl,
                .score_chars = slen + fixed_chars + match_chars,
                .is_raw = false,
            };
        }
        matched_any = true;
        if (!*has_best || cand.score_chars > best->score_chars ||
            (cand.score_chars == best->score_chars && cand.is_raw && !best->is_raw)) {
            *best = cand;
            *has_best = true;
        }
    }
    return matched_any;
}

static bool ja_find_okurigana(const fold_tables *t, const fold_unit *u, const ja_keys *jk, size_t j,
                              ja_oku_match *out_match) {
    if (t->ja_okurigana.count == 0u || t->japanese_oku_stem_longest == 0u) {
        return false;
    }
    size_t max_stem = t->japanese_oku_stem_longest < jk->n - j ? (size_t)t->japanese_oku_stem_longest : jk->n - j;
    size_t han_avail = 0;
    while (han_avail < max_stem && is_han_entry(fold_internal_entry_for(t, jk->cps[j + han_avail]))) {
        ++han_avail;
    }
    if (han_avail == 0) {
        return false;
    }
    ja_oku_match best = {0};
    bool has_best = false;
    for (size_t slen = han_avail; slen >= 1u; --slen) {
        size_t oku_start = j + slen;
        char oku_buf[JA_OKU_MAX_KANA * 4];
        size_t oku_off[JA_OKU_MAX_KANA + 1];
        uint32_t oku_hira[JA_OKU_MAX_KANA];
        size_t oku_avail = 0;
        size_t oku_bytes = 0;
        while (oku_avail < JA_OKU_MAX_KANA && oku_start + oku_avail < jk->n &&
               is_kana_unit(&u[oku_start + oku_avail]) && u[oku_start + oku_avail].cp != 0x30F5u &&
               u[oku_start + oku_avail].cp != 0x30F6u) {
            fold_kana_info kinfo;
            fold_internal_kana_info(t, fold_payload_of(u[oku_start + oku_avail].entry), &kinfo);
            uint32_t hira = kinfo.hira != 0u ? kinfo.hira : jk->cps[oku_start + oku_avail];
            oku_hira[oku_avail] = hira;
            oku_off[oku_avail] = oku_bytes;
            oku_bytes += fold_internal_encode_utf8(hira, oku_buf + oku_bytes);
            ++oku_avail;
        }
        oku_off[oku_avail] = oku_bytes;
        if (oku_avail == 0) {
            continue;
        }
        const char *stem_ptr = jk->keys + jk->offsets[j];
        size_t stem_bytes = jk->offsets[j + slen] - jk->offsets[j];
        bool hit =
            ja_scan_oku_stem(t, stem_ptr, stem_bytes, slen, oku_buf, oku_off, oku_hira, oku_avail, &best, &has_best);
        if (!hit && jk->var_keys != NULL) {
            const char *vptr = jk->var_keys + jk->var_off[j];
            size_t vbytes = jk->var_off[j + slen] - jk->var_off[j];
            (void)ja_scan_oku_stem(t, vptr, vbytes, slen, oku_buf, oku_off, oku_hira, oku_avail, &best, &has_best);
        }
    }
    if (!has_best) {
        return false;
    }
    *out_match = best;
    return true;
}

typedef struct ja_kana_seq {
    uint32_t cps[6];
    uint8_t len;
} ja_kana_seq;

static const ja_kana_seq JA_ASPECTUALS[] = {
    {{0x3044u, 0x3063u, 0x305Fu}, 3}, {{0x3044u, 0x308Bu}, 2}, {{0x3044u, 0x305Fu}, 2}, {{0x3044u, 0x304Fu}, 2},
    {{0x304Fu, 0x308Bu}, 2},          {{0x304Du, 0x305Fu}, 2}, {{0x308Bu}, 1},          {{0x305Fu}, 1},
};

static const ja_kana_seq JA_TERMINALS[] = {
    {{0x307Eu, 0x305Bu, 0x3093u, 0x3067u, 0x3057u, 0x305Fu}, 6},
    {{0x304Fu, 0x306Au, 0x304Bu, 0x3063u, 0x305Fu}, 5},
    {{0x306Au, 0x304Bu, 0x3063u, 0x305Fu}, 4},
    {{0x306Au, 0x3051u, 0x308Cu, 0x3070u}, 4},
    {{0x307Eu, 0x3057u, 0x3087u, 0x3046u}, 4},
    {{0x304Fu, 0x306Au, 0x3044u}, 3},
    {{0x304Bu, 0x3063u, 0x305Fu}, 3},
    {{0x3051u, 0x308Cu, 0x3070u}, 3},
    {{0x307Eu, 0x305Bu, 0x3093u}, 3},
    {{0x307Eu, 0x3057u, 0x305Fu}, 3},
    {{0x307Eu, 0x3057u, 0x3066u}, 3},
    {{0x305Fu, 0x3089u}, 2},
    {{0x305Fu, 0x308Au}, 2},
    {{0x306Au, 0x3044u}, 2},
    {{0x307Eu, 0x3059u}, 2},
    {{0x3088u, 0x3046u}, 2},
    {{0x305Fu, 0x3044u}, 2},
    {{0x308Bu}, 1},
    {{0x305Fu}, 1},
    {{0x3046u}, 1},
    {{0x3044u}, 1},
    {{0x304Fu}, 1},
    {{0x3055u}, 1},
    {{0x305Au}, 1},
    {{0x306Cu}, 1},
    {{0x308Du}, 1},
};

static uint32_t kana_hira_cp(const fold_tables *t, const fold_unit *u) {
    fold_kana_info info;
    fold_internal_kana_info(t, fold_payload_of(u->entry), &info);
    return info.hira != 0u ? info.hira : u->cp;
}

static bool is_small_mora_kana(uint32_t hira) {
    return hira == 0x3041u || hira == 0x3043u || hira == 0x3045u || hira == 0x3047u || hira == 0x3049u ||
           hira == 0x3083u || hira == 0x3085u || hira == 0x3087u || hira == 0x308Eu;
}

static bool is_onbin_prev(uint32_t hira) {
    return hira == 0x3093u || hira == 0x3044u;
}

static bool ja_match_hira_seq(const fold_tables *t, const fold_unit *u, size_t n, size_t pos, const uint32_t *seq,
                              size_t seq_len) {
    if (pos + seq_len > n) {
        return false;
    }
    for (size_t i = 0; i < seq_len; ++i) {
        if (!is_kana_unit(&u[pos + i]) || kana_hira_cp(t, &u[pos + i]) != seq[i]) {
            return false;
        }
    }
    return true;
}

static size_t ja_match_hira_table(const fold_tables *t, const fold_unit *u, size_t n, size_t pos,
                                  const ja_kana_seq *table, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (ja_match_hira_seq(t, u, n, pos, table[i].cps, table[i].len)) {
            return table[i].len;
        }
    }
    return 0;
}

static size_t ja_absorb_units(const fold_unit *u, size_t *pos, size_t count, fold_unit *kbuf, size_t *kana_len) {
    size_t absorbed = 0;
    while (absorbed < count && *kana_len < KANA_READING_CAP) {
        kbuf[(*kana_len)++] = u[(*pos)++];
        ++absorbed;
    }
    return absorbed;
}

static size_t ja_absorb_mora(const fold_tables *t, const fold_unit *u, size_t n, size_t *pos, fold_unit *kbuf,
                             size_t *kana_len) {
    if (*pos >= n || !is_kana_unit(&u[*pos]) || *kana_len >= KANA_READING_CAP) {
        return 0;
    }
    size_t absorbed = ja_absorb_units(u, pos, 1u, kbuf, kana_len);
    if (*pos < n && is_kana_unit(&u[*pos])) {
        fold_kana_info info;
        fold_internal_kana_info(t, fold_payload_of(u[*pos].entry), &info);
        if (info.kind == FOLD_KANA_DAKUTEN || info.kind == FOLD_KANA_HANDAKUTEN) {
            absorbed += ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        }
    }
    if (*pos < n && is_kana_unit(&u[*pos]) && is_small_mora_kana(kana_hira_cp(t, &u[*pos]))) {
        absorbed += ja_absorb_units(u, pos, 1u, kbuf, kana_len);
    }
    return absorbed;
}

static bool ja_starts_entry(const fold_ctx *ctx, const ja_keys *jk, size_t pos) {
    fold_word w;
    size_t wlen = 0;
    return ja_find_longest_entry(ctx, jk, pos, true, &w, &wlen);
}

static void ja_try_aspectual(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t *pos, fold_unit *kbuf,
                             size_t *kana_len) {
    if (*pos >= jk->n || !is_kana_unit(&u[*pos]) || ja_starts_entry(ctx, jk, *pos)) {
        return;
    }
    size_t alen =
        ja_match_hira_table(ctx->tables, u, jk->n, *pos, JA_ASPECTUALS, sizeof JA_ASPECTUALS / sizeof JA_ASPECTUALS[0]);
    if (alen > 0) {
        (void)ja_absorb_units(u, pos, alen, kbuf, kana_len);
    }
}

static bool ja_coalesce_step0(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t *pos, fold_unit *kbuf,
                              size_t *kana_len) {
    const fold_tables *t = ctx->tables;
    if (*kana_len == 0 || kana_hira_cp(t, &kbuf[*kana_len - 1]) != 0x3063u) {
        return false;
    }
    size_t mora_start = *kana_len;
    if (ja_absorb_mora(t, u, jk->n, pos, kbuf, kana_len) == 0) {
        return true;
    }
    size_t mora_len = *kana_len - mora_start;
    uint32_t first = kana_hira_cp(t, &kbuf[mora_start]);
    if (mora_len == 1 && first == 0x3066u) {
        ja_try_aspectual(ctx, u, jk, pos, kbuf, kana_len);
        return true;
    }
    if (mora_len == 1 && first == 0x305Fu) {
        if (*pos < jk->n && is_kana_unit(&u[*pos])) {
            uint32_t nxt = kana_hira_cp(t, &u[*pos]);
            if (nxt == 0x3089u || nxt == 0x308Au) {
                (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
            }
        }
        return true;
    }
    if (mora_len == 2 && (first == 0x3061u || first == 0x3058u) && kana_hira_cp(t, &kbuf[mora_start + 1]) == 0x3083u) {
        static const uint32_t TTA[2] = {0x3063u, 0x305Fu};
        static const uint32_t TTE[2] = {0x3063u, 0x3066u};
        static const uint32_t U_SEQ[1] = {0x3046u};
        if (ja_match_hira_seq(t, u, jk->n, *pos, TTA, 2)) {
            (void)ja_absorb_units(u, pos, 2u, kbuf, kana_len);
        } else if (ja_match_hira_seq(t, u, jk->n, *pos, TTE, 2)) {
            (void)ja_absorb_units(u, pos, 2u, kbuf, kana_len);
            ja_try_aspectual(ctx, u, jk, pos, kbuf, kana_len);
        } else if (ja_match_hira_seq(t, u, jk->n, *pos, U_SEQ, 1)) {
            (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        }
        return true;
    }
    return false;
}

static bool ja_coalesce_step1_one(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t *pos,
                                  fold_unit *kbuf, size_t *kana_len, bool *out_stop) {
    const fold_tables *t = ctx->tables;
    static const ja_kana_seq SIMPLE_CONT[] = {
        {{0x3089u, 0x308Cu}, 2},
        {{0x3055u, 0x305Bu}, 2},
        {{0x305Fu, 0x304Fu}, 2},
        {{0x304Bu, 0x3063u}, 2},
    };
    static const uint32_t KEREBA[3] = {0x3051u, 0x308Cu, 0x3070u};
    static const uint32_t NAKU[2] = {0x306Au, 0x304Fu};
    static const uint32_t CHA[2] = {0x3061u, 0x3083u};
    static const uint32_t JA[2] = {0x3058u, 0x3083u};
    static const uint32_t TTA[2] = {0x3063u, 0x305Fu};
    static const uint32_t TTE[2] = {0x3063u, 0x3066u};
    static const uint32_t U_SEQ[1] = {0x3046u};

    size_t clen = ja_match_hira_table(t, u, jk->n, *pos, SIMPLE_CONT, sizeof SIMPLE_CONT / sizeof SIMPLE_CONT[0]);
    if (clen > 0) {
        (void)ja_absorb_units(u, pos, clen, kbuf, kana_len);
        *out_stop = false;
        return true;
    }
    if (ja_match_hira_seq(t, u, jk->n, *pos, KEREBA, 3)) {
        (void)ja_absorb_units(u, pos, 3u, kbuf, kana_len);
        *out_stop = true;
        return true;
    }
    if (ja_match_hira_seq(t, u, jk->n, *pos, NAKU, 2)) {
        (void)ja_absorb_units(u, pos, 2u, kbuf, kana_len);
        *out_stop = !(*pos < jk->n && is_kana_unit(&u[*pos]) && kana_hira_cp(t, &u[*pos]) == 0x3066u);
        return true;
    }
    if (ja_match_hira_seq(t, u, jk->n, *pos, CHA, 2) || ja_match_hira_seq(t, u, jk->n, *pos, JA, 2)) {
        if (ja_match_hira_seq(t, u, jk->n, *pos + 2, TTA, 2)) {
            (void)ja_absorb_units(u, pos, 4u, kbuf, kana_len);
            *out_stop = true;
            return true;
        }
        if (ja_match_hira_seq(t, u, jk->n, *pos + 2, TTE, 2)) {
            (void)ja_absorb_units(u, pos, 4u, kbuf, kana_len);
            ja_try_aspectual(ctx, u, jk, pos, kbuf, kana_len);
            *out_stop = true;
            return true;
        }
        if (ja_match_hira_seq(t, u, jk->n, *pos + 2, U_SEQ, 1)) {
            (void)ja_absorb_units(u, pos, 3u, kbuf, kana_len);
            *out_stop = true;
            return true;
        }
    }
    uint32_t cur = kana_hira_cp(t, &u[*pos]);
    if (cur == 0x308Cu || cur == 0x305Bu) {
        (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        *out_stop = false;
        return true;
    }
    if (cur == 0x3066u || (cur == 0x3067u && *kana_len > 0 && is_onbin_prev(kana_hira_cp(t, &kbuf[*kana_len - 1])))) {
        (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        ja_try_aspectual(ctx, u, jk, pos, kbuf, kana_len);
        *out_stop = true;
        return true;
    }
    return false;
}

static void ja_coalesce_oku_tail(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t *pos,
                                 fold_unit *kbuf, size_t *kana_len) {
    const fold_tables *t = ctx->tables;
    if (ja_coalesce_step0(ctx, u, jk, pos, kbuf, kana_len)) {
        return;
    }
    for (int step = 0; step < 2; ++step) {
        if (*pos >= jk->n || !is_kana_unit(&u[*pos]) || ja_starts_entry(ctx, jk, *pos)) {
            break;
        }
        bool stop = false;
        if (!ja_coalesce_step1_one(ctx, u, jk, pos, kbuf, kana_len, &stop)) {
            break;
        }
        if (stop) {
            return;
        }
    }
    if (*kana_len >= 2 && kana_hira_cp(t, &kbuf[*kana_len - 2]) == 0x306Au &&
        kana_hira_cp(t, &kbuf[*kana_len - 1]) == 0x304Fu && *pos < jk->n && is_kana_unit(&u[*pos]) &&
        kana_hira_cp(t, &u[*pos]) == 0x3066u && !ja_starts_entry(ctx, jk, *pos)) {
        (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        ja_try_aspectual(ctx, u, jk, pos, kbuf, kana_len);
        return;
    }
    if (*pos < jk->n && is_kana_unit(&u[*pos]) && !ja_starts_entry(ctx, jk, *pos)) {
        size_t tlen =
            ja_match_hira_table(t, u, jk->n, *pos, JA_TERMINALS, sizeof JA_TERMINALS / sizeof JA_TERMINALS[0]);
        if (tlen > 0) {
            (void)ja_absorb_units(u, pos, tlen, kbuf, kana_len);
        } else if (kana_hira_cp(t, &u[*pos]) == 0x3060u && *kana_len > 0 &&
                   is_onbin_prev(kana_hira_cp(t, &kbuf[*kana_len - 1]))) {
            (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        }
    }
    if (*kana_len > 0 && kana_hira_cp(t, &kbuf[*kana_len - 1]) == 0x3063u) {
        (void)ja_absorb_mora(t, u, jk->n, pos, kbuf, kana_len);
    }
}

static fold_str ja_pick_reading(const fold_ctx *ctx, fold_str primary, fold_str alternate, uint32_t src) {
    if ((alternate & 0xFFu) == 0u || ctx->pinyin == NULL) {
        return primary;
    }
    fold_internal_plan_position(ctx->pinyin, 2u, src, 2u);
    if (ctx->pinyin->counting) {
        return primary;
    }
    uint8_t choice = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
    return choice == 1u ? alternate : primary;
}

static size_t ja_emit_okurigana(const fold_ctx *ctx, const ja_oku_match *m, const fold_unit *u, const ja_keys *jk,
                                size_t j, int style, size_t run_start, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_str chosen = ja_pick_reading(ctx, m->entry.reading, m->entry.alternate, u[j].src);
    fold_str_view view = fold_pool_view(t, chosen);
    size_t read_bytes = view.len;
    size_t src_span = m->stem_len + m->fixed_chars;
    size_t pos = j + src_span;
    if (!m->is_raw) {
        fold_str_view ov = fold_pool_view(t, m->entry.okurigana);
        if (read_bytes >= ov.len) {
            read_bytes -= ov.len;
        }
        src_span = m->stem_len;
        pos = j + m->stem_len;
    }

    uint32_t r_cps[KANA_READING_CAP];
    size_t count = 0;
    size_t vpos = 0;
    while (vpos < read_bytes && count < KANA_READING_CAP) {
        uint32_t cp = 0;
        size_t step = fold_internal_decode_utf8(view.data, read_bytes, vpos, &cp);
        if (step == 0) {
            break;
        }
        r_cps[count++] = cp;
        vpos += step;
    }
    fold_unit kbuf[KANA_READING_CAP];
    size_t kana_len = count;
    for (size_t r = 0; r < count; ++r) {
        size_t src_idx = j + ((2u * r + 1u) * src_span) / (2u * count);
        kbuf[r] = (fold_unit){
            .cp = r_cps[r],
            .entry = fold_internal_entry_for(t, r_cps[r]),
            .src = u[src_idx].src,
        };
    }
    if (!m->is_raw) {
        (void)ja_absorb_units(u, &pos, m->fixed_chars + m->absorb_infl, kbuf, &kana_len);
    }
    ja_coalesce_oku_tail(ctx, u, jk, &pos, kbuf, &kana_len);
    if ((ctx->pinyin == NULL || !ctx->pinyin->counting) && kana_len > 0) {
        space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
        fold_internal_kana(ctx, kbuf, kana_len, style, out);
        end_token_space(out, mark);
    }
    return pos - j;
}

static bool ja_is_k_row(uint32_t cp) {
    return cp == 0x304Bu || cp == 0x304Du || cp == 0x304Fu || cp == 0x3051u || cp == 0x3053u;
}

static bool ja_is_s_row(uint32_t cp) {
    return cp == 0x3055u || cp == 0x3057u || cp == 0x3059u || cp == 0x305Bu || cp == 0x305Du;
}

static bool ja_is_t_row(uint32_t cp) {
    return cp == 0x305Fu || cp == 0x3061u || cp == 0x3064u || cp == 0x3066u || cp == 0x3068u;
}

static bool ja_is_p_row(uint32_t cp) {
    return cp == 0x3071u || cp == 0x3074u || cp == 0x3077u || cp == 0x307Au || cp == 0x307Du;
}

static bool ja_is_h_row(uint32_t cp) {
    return cp == 0x306Fu || cp == 0x3072u || cp == 0x3075u || cp == 0x3078u || cp == 0x307Bu;
}

static bool ja_is_synth_kanji(const fold_tables *t, const fold_unit *u, const ja_keys *jk, size_t pos) {
    if (is_ja_evidence_cp(u[pos].cp) || !is_han_entry(fold_internal_entry_for(t, jk->cps[pos]))) {
        return false;
    }
    fold_ja_kanji jkan;
    return ja_lookup_kanji(t, jk->cps[pos], &jkan);
}

static size_t ja_try_compound_synthesis(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t j, int style,
                                        size_t run_start, fold_out *out) {
    const fold_tables *t = ctx->tables;
    if (!ja_is_synth_kanji(t, u, jk, j)) {
        return 0;
    }
    size_t span = 1u;
    while (j + span < jk->n && ja_is_synth_kanji(t, u, jk, j + span)) {
        if (j + span + 1u < jk->n && is_iteration_mark(u[j + span + 1u].cp)) {
            break;
        }
        fold_word w;
        size_t wlen = 0;
        ja_oku_match om;
        if (ja_find_longest_entry(ctx, jk, j + span, true, &w, &wlen) || ja_find_okurigana(t, u, jk, j + span, &om)) {
            break;
        }
        ++span;
    }
    if (span < 2u) {
        return 0;
    }
    if (ctx->pinyin != NULL && ctx->pinyin->counting) {
        return span;
    }

    fold_unit kbuf[KANA_READING_CAP];
    size_t kana_len = 0;
    size_t prev_part_len = 0;
    for (size_t m = 0; m < span; ++m) {
        fold_ja_kanji jkan;
        if (!ja_lookup_kanji(t, jk->cps[j + m], &jkan)) {
            break;
        }
        fold_str rstr = (jkan.on_reading & 0xFFu) != 0u ? jkan.on_reading : jkan.reading;
        uint32_t part[KANA_READING_CAP];
        size_t plen = ja_decode_kana_str(t, rstr, part, KANA_READING_CAP);
        if (plen == 0) {
            prev_part_len = 0;
            continue;
        }
        if (m > 0 && prev_part_len >= 2u && kana_len > 0) {
            uint32_t plast = kbuf[kana_len - 1u].cp;
            uint32_t nfirst = part[0];
            if (plast == 0x3064u && (ja_is_k_row(nfirst) || ja_is_s_row(nfirst) || ja_is_t_row(nfirst) ||
                                     ja_is_p_row(nfirst) || ja_is_h_row(nfirst))) {
                kbuf[kana_len - 1u].cp = 0x3063u;
                kbuf[kana_len - 1u].entry = fold_internal_entry_for(t, 0x3063u);
                if (ja_is_h_row(nfirst)) {
                    part[0] = nfirst + 2u;
                }
            } else if (plast == 0x304Fu && ja_is_k_row(nfirst)) {
                kbuf[kana_len - 1u].cp = 0x3063u;
                kbuf[kana_len - 1u].entry = fold_internal_entry_for(t, 0x3063u);
            }
        }
        for (size_t r = 0; r < plen && kana_len < KANA_READING_CAP; ++r) {
            kbuf[kana_len++] = (fold_unit){
                .cp = part[r],
                .entry = fold_internal_entry_for(t, part[r]),
                .src = u[j + m].src,
            };
        }
        prev_part_len = plen;
    }
    if (kana_len > 0) {
        space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
        fold_internal_kana(ctx, kbuf, kana_len, style, out);
        end_token_space(out, mark);
    }
    return span;
}

static size_t ja_emit_iterated_kanji(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t j, int style,
                                     size_t run_start, fold_out *out) {
    const fold_tables *t = ctx->tables;
    if (j + 1u >= jk->n || !is_iteration_mark(u[j + 1u].cp) || !is_han_entry(fold_internal_entry_for(t, jk->cps[j]))) {
        return 0;
    }
    fold_ja_kanji jkan;
    if (!ja_lookup_kanji(t, jk->cps[j], &jkan)) {
        return 0;
    }
    size_t reps = 2u;
    while (j + reps < jk->n && is_iteration_mark(u[j + reps].cp)) {
        ++reps;
    }
    fold_str chosen = ja_pick_reading(ctx, jkan.reading, jkan.alternate, u[j].src);
    if (ctx->pinyin != NULL && ctx->pinyin->counting) {
        return reps;
    }
    uint32_t part[KANA_READING_CAP];
    size_t plen = ja_decode_kana_str(t, chosen, part, KANA_READING_CAP);
    fold_unit kbuf[KANA_READING_CAP];
    size_t kana_len = 0;
    for (size_t rep = 0; rep < reps; ++rep) {
        for (size_t r = 0; r < plen && kana_len < KANA_READING_CAP; ++r) {
            kbuf[kana_len++] = (fold_unit){
                .cp = part[r],
                .entry = fold_internal_entry_for(t, part[r]),
                .src = u[j + rep].src,
            };
        }
    }
    if (kana_len > 0) {
        space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
        fold_internal_kana(ctx, kbuf, kana_len, style, out);
        end_token_space(out, mark);
    }
    return reps;
}

static bool ja_emit_special_symbol(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, size_t j, int style,
                                   size_t run_start, fold_out *out) {
    uint32_t cp = u[j].cp;
    uint32_t kana[2];
    size_t klen = 0;
    if (cp == 0x3006u) {
        kana[0] = 0x3057u;
        kana[1] = 0x3081u;
        klen = 2u;
    } else if (cp == 0x303Cu) {
        kana[0] = 0x307Eu;
        kana[1] = 0x3059u;
        klen = 2u;
    } else if (cp == 0x30F5u || cp == 0x30F6u) {
        bool use_ka = is_numeral_before(ctx, jk->cps, j) ||
                      (j + 1u < jk->n && (is_ke_counter_head(jk->cps[j + 1u]) ||
                                          (jk->var_cps != NULL && is_ke_counter_head(jk->var_cps[j + 1u]))));
        kana[0] = use_ka ? 0x304Bu : 0x304Cu;
        klen = 1u;
    } else {
        return false;
    }
    if (ctx->pinyin == NULL || !ctx->pinyin->counting) {
        space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
        emit_kana_cps(ctx, kana, klen, u, j, 1u, style, out);
        end_token_space(out, mark);
    }
    return true;
}

static void emit_japanese_pure_han_single(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, int style,
                                          fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool emit = ctx->pinyin == NULL || !ctx->pinyin->counting;
    fold_word w;
    if (is_digit_cp(ctx->before) && ja_find_word_at_len(t, &t->ja_counters, jk, 0, 1u, false, &w)) {
        fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[0].src);
        if (emit) {
            emit_kana_reading(ctx, chosen, u, 0, 1u, style, out);
        }
        return;
    }
    if (ja_match_piece_exact(t, jk, 0, 1u, false, false, false, &w)) {
        fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[0].src);
        if (emit) {
            emit_kana_reading(ctx, chosen, u, 0, 1u, style, out);
        }
        return;
    }
    fold_ja_kanji jkan;
    if (is_han_entry(fold_internal_entry_for(t, jk->cps[0])) && ja_lookup_kanji(t, jk->cps[0], &jkan) &&
        (jkan.cp & FOLD_JA_KANJI_STANDALONE_BIT) != 0u) {
        fold_str chosen = ja_pick_reading(ctx, jkan.reading, jkan.alternate, u[0].src);
        if (emit) {
            emit_kana_reading(ctx, chosen, u, 0, 1u, style, out);
        }
        return;
    }
    if (emit) {
        emit_surface(t, jk->cps[0], u[0].src, out);
    }
}

static void emit_japanese_pure_han(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, int style,
                                   fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool emit = ctx->pinyin == NULL || !ctx->pinyin->counting;
    size_t n = jk->n;
    size_t run_start = out->len;
    if (n == 1u) {
        emit_japanese_pure_han_single(ctx, u, jk, style, out);
        return;
    }
    bool prefer_cnt = is_digit_cp(ctx->before);
    fold_word whole;
    if (ja_match_piece_exact(t, jk, 0, n, false, prefer_cnt, false, &whole)) {
        fold_str chosen = ja_pick_reading(ctx, whole.value, whole.alternate, u[0].src);
        if (emit) {
            emit_kana_reading(ctx, chosen, u, 0, n, style, out);
        }
        return;
    }

    uint32_t max_dict = ja_max_dict_len(t);
    bool reach_stack[HAN_STACK_CAP + 1];
    size_t next_stack[HAN_STACK_CAP + 1];
    bool *reachable = reach_stack;
    size_t *next_pos = next_stack;
    size_t reach_bytes = 0;
    size_t next_bytes = 0;
    if (n > HAN_STACK_CAP) {
        if (n + 1u > SIZE_MAX / sizeof(size_t)) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        reach_bytes = (n + 1u) * sizeof(bool);
        next_bytes = (n + 1u) * sizeof(size_t);
        reachable = fold_internal_alloc(ctx->alloc, reach_bytes, alignof(bool));
        next_pos = fold_internal_alloc(ctx->alloc, next_bytes, alignof(size_t));
        if (reachable == NULL || next_pos == NULL) {
            out->status = FOLD_NO_MEMORY;
            goto cleanup;
        }
    }
    memset(reachable, 0, (n + 1u) * sizeof(bool));
    reachable[n] = true;
    for (size_t i = n - 1u; i-- > 0;) {
        size_t avail = n - i;
        size_t max_len = max_dict < avail ? (size_t)max_dict : avail;
        for (size_t len = max_len; len >= 2u; --len) {
            if (!reachable[i + len]) {
                continue;
            }
            fold_word w;
            bool pcnt = i == 0 && prefer_cnt;
            if (ja_match_piece_exact(t, jk, i, len, false, pcnt, false, &w)) {
                reachable[i] = true;
                next_pos[i] = i + len;
                break;
            }
        }
    }
    if (!reachable[0]) {
        if (emit) {
            for (size_t k = 0; k < n; ++k) {
                emit_surface(t, jk->cps[k], u[k].src, out);
            }
        }
        goto cleanup;
    }
    for (size_t j = 0; j < n; j = next_pos[j]) {
        size_t len = next_pos[j] - j;
        fold_word w = {0};
        bool pcnt = j == 0 && prefer_cnt;
        (void)ja_match_piece_exact(t, jk, j, len, false, pcnt, false, &w);
        fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[j].src);
        if (emit) {
            space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
            emit_kana_reading(ctx, chosen, u, j, len, style, out);
            end_token_space(out, mark);
        }
    }

cleanup:
    if (reach_bytes > 0) {
        if (reachable != NULL) {
            fold_internal_free(ctx->alloc, reachable, reach_bytes, alignof(bool));
        }
        if (next_pos != NULL) {
            fold_internal_free(ctx->alloc, next_pos, next_bytes, alignof(size_t));
        }
    }
}

static void emit_japanese_run_body(const fold_ctx *ctx, const fold_unit *u, const ja_keys *jk, int style,
                                   fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool emit = ctx->pinyin == NULL || !ctx->pinyin->counting;
    size_t run_start = out->len;
    for (size_t j = 0; j < jk->n;) {
        fold_word w;
        size_t wlen = 0;
        if (ja_find_longest_entry(ctx, jk, j, true, &w, &wlen)) {
            fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[j].src);
            if (emit) {
                space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
                emit_kana_reading(ctx, chosen, u, j, wlen, style, out);
                end_token_space(out, mark);
            }
            j += wlen;
            continue;
        }
        ja_oku_match oku;
        if (ja_find_okurigana(t, u, jk, j, &oku)) {
            j += ja_emit_okurigana(ctx, &oku, u, jk, j, style, run_start, out);
            continue;
        }
        size_t iter_len = ja_emit_iterated_kanji(ctx, u, jk, j, style, run_start, out);
        if (iter_len > 0) {
            j += iter_len;
            continue;
        }
        if (ja_emit_special_symbol(ctx, u, jk, j, style, run_start, out)) {
            ++j;
            continue;
        }
        size_t synth_len = ja_try_compound_synthesis(ctx, u, jk, j, style, run_start, out);
        if (synth_len > 0) {
            j += synth_len;
            continue;
        }
        fold_ja_kanji jkan;
        if (is_han_entry(fold_internal_entry_for(t, jk->cps[j])) && ja_lookup_kanji(t, jk->cps[j], &jkan)) {
            fold_str chosen = ja_pick_reading(ctx, jkan.reading, jkan.alternate, u[j].src);
            if (emit) {
                space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
                emit_kana_reading(ctx, chosen, u, j, 1u, style, out);
                end_token_space(out, mark);
            }
            ++j;
            continue;
        }
        if (is_kana_unit(&u[j])) {
            size_t klen = 1u;
            while (j + klen < jk->n && is_kana_unit(&u[j + klen]) && u[j + klen].cp != 0x30F5u &&
                   u[j + klen].cp != 0x30F6u) {
                ++klen;
            }
            if (emit) {
                space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
                fold_internal_kana(ctx, u + j, klen, style, out);
                end_token_space(out, mark);
            }
            j += klen;
            continue;
        }
        if (emit) {
            space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
            emit_surface(t, jk->cps[j], u[j].src, out);
            end_token_space(out, mark);
        }
        ++j;
    }
}

static void ja_encode_keys(const uint32_t *cps, size_t n, char *buf, size_t *off) {
    size_t len = 0;
    for (size_t k = 0; k < n; ++k) {
        off[k] = len;
        len += fold_internal_encode_utf8(cps[k], buf + len);
    }
    off[n] = len;
}

static bool ja_build_keys(const fold_ctx *ctx, const fold_unit *u, size_t n, uint32_t *cps, uint32_t *raw_cps,
                          uint32_t *var_cps, char *keys, size_t *offsets, size_t stride_k, size_t stride_o,
                          ja_keys *out_jk) {
    const fold_tables *t = ctx->tables;
    char *raw_keys = keys + stride_k;
    char *var_keys = keys + stride_k * 2u;
    char *raw_var_keys = keys + stride_k * 3u;
    size_t *raw_off = offsets + stride_o;
    size_t *var_off = offsets + stride_o * 2u;
    size_t *raw_var_off = offsets + stride_o * 3u;

    bool has_iter = false;
    bool has_ja_evidence = false;
    for (size_t k = 0; k < n; ++k) {
        if (is_kana_unit(&u[k]) || is_ja_evidence_cp(u[k].cp)) {
            has_ja_evidence = true;
        }
        uint32_t raw_cp = u[k].cp;
        uint32_t cp = raw_cp;
        if (is_iteration_mark(cp)) {
            has_iter = true;
            raw_cp = 0x3005u;
            if (k > 0 && is_han_entry(fold_internal_entry_for(t, cps[k - 1]))) {
                cp = cps[k - 1];
            } else if (k == 0 && ctx->before != 0u && is_han_entry(fold_internal_entry_for(t, ctx->before))) {
                cp = ctx->before;
            }
        }
        cps[k] = cp;
        raw_cps[k] = raw_cp;
    }
    ja_encode_keys(cps, n, keys, offsets);
    if (has_iter) {
        ja_encode_keys(raw_cps, n, raw_keys, raw_off);
    }

    bool has_var = ja_normalize_variants(t, cps, n, var_cps);
    bool has_raw_var = false;
    if (has_var) {
        ja_encode_keys(var_cps, n, var_keys, var_off);
        if (has_iter) {
            for (size_t k = 0; k < n; ++k) {
                uint32_t mapped = fold_internal_ja_variant(t, raw_cps[k]);
                raw_cps[k] = (mapped != 0u) ? mapped : raw_cps[k];
            }
            ja_encode_keys(raw_cps, n, raw_var_keys, raw_var_off);
            has_raw_var = true;
        }
    }

    *out_jk = (ja_keys){
        .cps = cps,
        .var_cps = has_var ? var_cps : NULL,
        .keys = keys,
        .offsets = offsets,
        .raw_keys = has_iter ? raw_keys : NULL,
        .raw_off = has_iter ? raw_off : NULL,
        .var_keys = has_var ? var_keys : NULL,
        .var_off = has_var ? var_off : NULL,
        .raw_var_keys = has_raw_var ? raw_var_keys : NULL,
        .raw_var_off = has_raw_var ? raw_var_off : NULL,
        .n = n,
    };
    return has_ja_evidence;
}

void fold_internal_japanese_run(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    uint32_t cp_stack[HAN_STACK_CAP * 3] = {0};
    char key_stack[HAN_STACK_CAP * 16];
    size_t off_stack[(HAN_STACK_CAP + 1) * 4];

    uint32_t *cps = cp_stack;
    uint32_t *raw_cps = cp_stack + HAN_STACK_CAP;
    uint32_t *var_cps = cp_stack + HAN_STACK_CAP * 2;
    char *keys = key_stack;
    size_t *offsets = off_stack;
    size_t cp_bytes = 0;
    size_t key_bytes = 0;
    size_t off_bytes = 0;

    if (n > HAN_STACK_CAP) {
        if (n > SIZE_MAX / (3u * sizeof *cps) || n > SIZE_MAX / 16u || n + 1u > SIZE_MAX / (4u * sizeof *offsets)) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        cp_bytes = n * 3u * sizeof *cps;
        key_bytes = n * 16u;
        off_bytes = (n + 1u) * 4u * sizeof *offsets;
        cps = fold_internal_alloc(ctx->alloc, cp_bytes, alignof(uint32_t));
        keys = fold_internal_alloc(ctx->alloc, key_bytes, 1);
        offsets = fold_internal_alloc(ctx->alloc, off_bytes, alignof(size_t));
        if (cps == NULL || keys == NULL || offsets == NULL) {
            out->status = FOLD_NO_MEMORY;
            goto cleanup;
        }
        raw_cps = cps + n;
        var_cps = cps + n * 2u;
    }

    size_t stride_k = n > HAN_STACK_CAP ? n * 4u : (size_t)(HAN_STACK_CAP * 4);
    size_t stride_o = n > HAN_STACK_CAP ? n + 1u : (size_t)(HAN_STACK_CAP + 1);
    ja_keys jk;
    bool has_ja_evidence = ja_build_keys(ctx, u, n, cps, raw_cps, var_cps, keys, offsets, stride_k, stride_o, &jk);
    if (has_ja_evidence) {
        emit_japanese_run_body(ctx, u, &jk, style, out);
    } else {
        emit_japanese_pure_han(ctx, u, &jk, style, out);
    }

cleanup:
    if (cp_bytes > 0) {
        if (cps != NULL) {
            fold_internal_free(ctx->alloc, cps, cp_bytes, alignof(uint32_t));
        }
        if (keys != NULL) {
            fold_internal_free(ctx->alloc, keys, key_bytes, 1);
        }
        if (offsets != NULL) {
            fold_internal_free(ctx->alloc, offsets, off_bytes, alignof(size_t));
        }
    }
}
