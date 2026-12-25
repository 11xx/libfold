#include "fold_internal.h"

enum {
    KANA_BUF_CAP = 32,
    KANA_READING_CAP = 256,
    HAN_STACK_CAP = 64,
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
        case FOLD_KANA_LONG:
            continue;
        case FOLD_KANA_SOKUON:
            pending_gemination = true;
            continue;
        case FOLD_KANA_ITERATION:
        case FOLD_KANA_VOICED_ITERATION:
            if (style == 0) {
                fold_internal_out_put_cp(out, info.hira, src);
                last_vowel = '\0';
                continue;
            }
            if (!has_last) {
                continue;
            }
            if (info.kind == FOLD_KANA_VOICED_ITERATION && last_info.voiced != 0u) {
                fold_internal_kana_info(t, last_info.voiced, &info);
            } else {
                info = last_info;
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

typedef struct zh_segment {
    fold_word word;
    bool has_word;
    size_t first;
    size_t length;
} zh_segment;

typedef struct zh_span_option {
    bool use_forward;
    uint8_t *choices;
    size_t choice_len;
    fold_out rendered;
} zh_span_option;

typedef struct zh_span_state {
    const fold_ctx *ctx;
    const fold_unit *u;
    const uint32_t *cps;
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

static void emit_chinese_segment(const fold_ctx *ctx, const zh_segment *seg, const fold_unit *u, const uint32_t *cps,
                                 uint8_t choice, size_t run_start, fold_out *out) {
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
            uint32_t src = u[idx].src;
            space_mark mark = begin_token_space(ctx, out, run_start, src);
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
    fold_han_reading_list readings;
    uint16_t pinyin_id = 0;
    if (fold_internal_han_reading_list(t, cps[j], &readings)) {
        uint32_t idx = readings.offset + (uint32_t)choice;
        if (idx < t->han_reading_ids.count) {
            pinyin_id = fold_read_u16(t->han_reading_ids.data, (size_t)idx * 2u);
        }
    } else {
        pinyin_id = fold_internal_han_pinyin_id(t, cps[j]);
    }
    space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
    if (pinyin_id > 0u && pinyin_id < t->pinyin.count) {
        fold_str py = fold_read_u32(t->pinyin.data, (size_t)pinyin_id * 4u);
        fold_internal_out_put_str(out, t, py, u[j].src);
    } else {
        emit_surface(t, cps[j], u[j].src, out);
    }
    end_token_space(out, mark);
}

static void emit_chinese_span(const fold_ctx *ctx, const zh_segment *segs, size_t count, const fold_unit *u,
                              const uint32_t *cps, const uint8_t *choices, size_t run_start, fold_out *out) {
    const fold_tables *t = ctx->tables;
    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        const zh_segment *seg = &segs[i];
        uint8_t choice = 0;
        fold_han_reading_list readings;
        bool poly = (seg->has_word && (seg->word.alternate & 0xFFu) != 0u) ||
                    (!seg->has_word && fold_internal_han_reading_list(t, cps[seg->first], &readings));
        if (poly) {
            choice = choices[pos++];
        }
        emit_chinese_segment(ctx, seg, u, cps, choice, run_start, out);
    }
}

static void emit_segment_with_plan(const fold_ctx *ctx, const zh_segment *seg, const fold_unit *u, const uint32_t *cps,
                                   size_t run_start, fold_out *out) {
    const fold_tables *t = ctx->tables;
    uint8_t choice = 0;
    if (seg->has_word) {
        if ((seg->word.alternate & 0xFFu) != 0u && ctx->pinyin != NULL) {
            fold_internal_plan_position(ctx->pinyin, 2u, u[seg->first].src, 0u);
            if (!ctx->pinyin->counting) {
                choice = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
            }
        }
    } else {
        fold_han_reading_list readings;
        if (ctx->pinyin != NULL && fold_internal_han_reading_list(t, cps[seg->first], &readings)) {
            fold_internal_plan_position(ctx->pinyin, readings.count, u[seg->first].src, 0u);
            if (!ctx->pinyin->counting) {
                choice = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
            }
        }
    }
    if (ctx->pinyin == NULL || !ctx->pinyin->counting) {
        emit_chinese_segment(ctx, seg, u, cps, choice, run_start, out);
    }
}

static size_t collect_span_radices(const fold_tables *t, const zh_segment *segs, size_t count, const uint32_t *cps,
                                   uint32_t *radices) {
    size_t rlen = 0;
    for (size_t i = 0; i < count; ++i) {
        const zh_segment *seg = &segs[i];
        if (seg->has_word) {
            if ((seg->word.alternate & 0xFFu) != 0u) {
                radices[rlen++] = 2u;
            }
        } else {
            fold_han_reading_list readings;
            if (fold_internal_han_reading_list(t, cps[seg->first], &readings)) {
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
    fold_out probe;
    fold_internal_out_init(&probe, st->ctx->alloc, false, seg_count * 8u);
    emit_chinese_span(st->ctx, segs, seg_count, st->u, st->cps, choice, 0u, &probe);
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

static void resolve_tied_span(const fold_ctx *ctx, const fold_unit *u, const uint32_t *cps, const zh_segment *fwd,
                              size_t fwd_len, const zh_segment *bwd, size_t bwd_len, size_t run_start, fold_out *out) {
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

    size_t b_rlen = collect_span_radices(ctx->tables, bwd, bwd_len, cps, b_rad);
    size_t f_rlen = collect_span_radices(ctx->tables, fwd, fwd_len, cps, f_rad);

    zh_span_state st = {
        .ctx = ctx,
        .u = u,
        .cps = cps,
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
            emit_segment_with_plan(ctx, &bwd[k], u, cps, run_start, out);
        }
    } else {
        fold_internal_plan_position(ctx->pinyin, (uint32_t)st.option_count, u[bwd[0].first].src, primary_count);
        if (!ctx->pinyin->counting) {
            uint8_t pick = fold_internal_plan_choice(ctx->pinyin, ctx->variant);
            const zh_span_option *sel = &st.options[pick];
            const zh_segment *segs = sel->use_forward ? fwd : bwd;
            size_t seg_count = sel->use_forward ? fwd_len : bwd_len;
            emit_chinese_span(ctx, segs, seg_count, u, cps, sel->choices, run_start, out);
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

static void emit_chinese_tied(const fold_ctx *ctx, const fold_unit *u, const uint32_t *cps, const zh_segment *fwd,
                              size_t fwd_len, const zh_segment *bwd, size_t bwd_len, size_t run_start, fold_out *out) {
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
            emit_segment_with_plan(ctx, &bwd[i], u, cps, run_start, out);
        }
        return;
    }

    for (size_t fi = 0, bi = 0; fi < fwd_len && bi < bwd_len;) {
        if (same_segment(&fwd[fi], &bwd[bi])) {
            emit_segment_with_plan(ctx, &bwd[bi], u, cps, run_start, out);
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
        resolve_tied_span(ctx, u, cps, fwd + fi, f_end - fi, bwd + bi, b_end - bi, run_start, out);
        fi = f_end;
        bi = b_end;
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
    size_t fwd_singles = single_char_count(fwd, fwd_len);
    size_t bwd_singles = single_char_count(bwd, bwd_len);
    size_t fwd_funcs = function_word_count(fwd, fwd_len, simp_cps);
    size_t bwd_funcs = function_word_count(bwd, bwd_len, simp_cps);

    bool tied = fwd_len == bwd_len && fwd_singles == bwd_singles && fwd_funcs == bwd_funcs;
    bool choose_fwd =
        fwd_len < bwd_len ||
        (fwd_len == bwd_len && (fwd_singles < bwd_singles || (fwd_singles == bwd_singles && fwd_funcs > bwd_funcs)));
    if (!tied) {
        const zh_segment *segs = choose_fwd ? fwd : bwd;
        size_t seg_count = choose_fwd ? fwd_len : bwd_len;
        for (size_t i = 0; i < seg_count; ++i) {
            emit_segment_with_plan(ctx, &segs[i], u, cps, run_start, out);
        }
    } else {
        emit_chinese_tied(ctx, u, cps, fwd, fwd_len, bwd, bwd_len, run_start, out);
    }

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

static void emit_kana_reading(const fold_ctx *ctx, fold_str reading_str, const fold_unit *u, size_t start_idx,
                              size_t span_len, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_str_view view = fold_pool_view(t, reading_str);
    if (view.len == 0) {
        return;
    }
    uint32_t cps[KANA_READING_CAP];
    size_t count = 0;
    size_t pos = 0;
    while (pos < view.len && count < KANA_READING_CAP) {
        uint32_t cp = 0;
        size_t consumed = fold_internal_decode_utf8(view.data, view.len, pos, &cp);
        if (consumed == 0) {
            break;
        }
        cps[count++] = cp;
        pos += consumed;
    }
    if (count == 0) {
        return;
    }
    fold_unit kana[KANA_READING_CAP];
    for (size_t r = 0; r < count; ++r) {
        size_t src_idx = start_idx + ((2u * r + 1u) * span_len) / (2u * count);
        kana[r] = (fold_unit){
            .cp = cps[r],
            .entry = fold_internal_entry_for(t, cps[r]),
            .src = u[src_idx].src,
        };
    }
    fold_internal_kana(ctx, kana, count, style, out);
}

static bool ja_longest_in_section(const fold_tables *t, const fold_section *sec, uint32_t longest, const char *keys,
                                  const size_t *offsets, size_t n, size_t j, fold_word *out_word, size_t *out_len) {
    if (longest == 0u || sec->count == 0u) {
        return false;
    }
    size_t avail = n - j;
    size_t max_len = longest < avail ? (size_t)longest : avail;
    for (size_t len = max_len; len >= 1u; --len) {
        size_t start = offsets[j];
        size_t end = offsets[j + len];
        if (fold_internal_find_word(t, sec, keys + start, end - start, out_word)) {
            *out_len = len;
            return true;
        }
    }
    return false;
}

static bool ja_find_word_or_name(const fold_tables *t, const char *keys, const size_t *offsets, size_t n, size_t j,
                                 fold_word *out_word, size_t *out_len) {
    fold_word w = {0};
    fold_word nm = {0};
    size_t wlen = 0;
    size_t nlen = 0;
    bool has_w = ja_longest_in_section(t, &t->ja_words, t->japanese_word_longest, keys, offsets, n, j, &w, &wlen);
    bool has_n = ja_longest_in_section(t, &t->ja_names, t->japanese_name_longest, keys, offsets, n, j, &nm, &nlen);
    if (!has_w && !has_n) {
        return false;
    }
    if (has_n && (!has_w || nlen > wlen)) {
        *out_word = nm;
        *out_len = nlen;
        return true;
    }
    *out_word = w;
    *out_len = wlen;
    return true;
}

static bool ja_find_okurigana(const fold_tables *t, const fold_unit *u, const uint32_t *cps, const char *keys,
                              const size_t *offsets, size_t n, size_t j, fold_ja_okurigana *out_oku, size_t *out_len) {
    if (t->ja_okurigana.count == 0u || t->japanese_oku_stem_longest == 0u) {
        return false;
    }
    size_t max_stem = t->japanese_oku_stem_longest < n - j ? (size_t)t->japanese_oku_stem_longest : n - j;
    size_t han_avail = 0;
    while (han_avail < max_stem && is_han_entry(fold_internal_entry_for(t, cps[j + han_avail]))) {
        ++han_avail;
    }
    if (han_avail == 0) {
        return false;
    }
    size_t best_total = 0;
    fold_ja_okurigana best_entry = {0};
    for (size_t slen = han_avail; slen >= 1u; --slen) {
        size_t oku_start = j + slen;
        char oku_buf[JA_OKU_MAX_KANA * 4];
        size_t oku_off[JA_OKU_MAX_KANA + 1];
        size_t oku_avail = 0;
        size_t oku_bytes = 0;
        while (oku_avail < JA_OKU_MAX_KANA && oku_start + oku_avail < n && is_kana_unit(&u[oku_start + oku_avail])) {
            fold_kana_info kinfo;
            fold_internal_kana_info(t, fold_payload_of(u[oku_start + oku_avail].entry), &kinfo);
            uint32_t hira = kinfo.hira != 0u ? kinfo.hira : cps[oku_start + oku_avail];
            oku_off[oku_avail] = oku_bytes;
            oku_bytes += fold_internal_encode_utf8(hira, oku_buf + oku_bytes);
            ++oku_avail;
        }
        oku_off[oku_avail] = oku_bytes;
        const char *stem_ptr = keys + offsets[j];
        size_t stem_bytes = offsets[j + slen] - offsets[j];
        for (size_t olen = oku_avail; olen >= 1u; --olen) {
            if (slen + olen <= best_total) {
                break;
            }
            fold_ja_okurigana entry;
            if (fold_internal_ja_okurigana_find(t, stem_ptr, stem_bytes, oku_buf, oku_off[olen], &entry)) {
                best_total = slen + olen;
                best_entry = entry;
                break;
            }
        }
    }
    if (best_total == 0) {
        return false;
    }
    *out_oku = best_entry;
    *out_len = best_total;
    return true;
}

static bool ja_find_word_or_name_with_raw(const fold_tables *t, const char *raw_keys, const size_t *raw_off,
                                          const char *keys, const size_t *offsets, size_t n, size_t j,
                                          fold_word *out_word, size_t *out_len) {
    fold_word raw_w = {0};
    fold_word exp_w = {0};
    size_t raw_len = 0;
    size_t exp_len = 0;
    bool has_raw = raw_keys != NULL && ja_find_word_or_name(t, raw_keys, raw_off, n, j, &raw_w, &raw_len);
    bool has_exp = ja_find_word_or_name(t, keys, offsets, n, j, &exp_w, &exp_len);
    if (!has_raw && !has_exp) {
        return false;
    }
    if (has_raw && (!has_exp || raw_len >= exp_len)) {
        *out_word = raw_w;
        *out_len = raw_len;
        return true;
    }
    *out_word = exp_w;
    *out_len = exp_len;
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

static bool ja_starts_word_or_name(const fold_tables *t, const char *raw_keys, const size_t *raw_off, const char *keys,
                                   const size_t *offsets, size_t n, size_t pos) {
    fold_word w;
    size_t wlen = 0;
    return ja_find_word_or_name_with_raw(t, raw_keys, raw_off, keys, offsets, n, pos, &w, &wlen);
}

static void ja_try_aspectual(const fold_tables *t, const fold_unit *u, size_t n, const char *raw_keys,
                             const size_t *raw_off, const char *keys, const size_t *offsets, size_t *pos,
                             fold_unit *kbuf, size_t *kana_len) {
    if (*pos >= n || !is_kana_unit(&u[*pos]) || ja_starts_word_or_name(t, raw_keys, raw_off, keys, offsets, n, *pos)) {
        return;
    }
    size_t alen = ja_match_hira_table(t, u, n, *pos, JA_ASPECTUALS, sizeof JA_ASPECTUALS / sizeof JA_ASPECTUALS[0]);
    if (alen > 0) {
        (void)ja_absorb_units(u, pos, alen, kbuf, kana_len);
    }
}

static bool ja_coalesce_step0(const fold_tables *t, const fold_unit *u, size_t n, const char *raw_keys,
                              const size_t *raw_off, const char *keys, const size_t *offsets, size_t *pos,
                              fold_unit *kbuf, size_t *kana_len) {
    if (*kana_len == 0 || kana_hira_cp(t, &kbuf[*kana_len - 1]) != 0x3063u) {
        return false;
    }
    size_t mora_start = *kana_len;
    if (ja_absorb_mora(t, u, n, pos, kbuf, kana_len) == 0) {
        return true;
    }
    size_t mora_len = *kana_len - mora_start;
    uint32_t first = kana_hira_cp(t, &kbuf[mora_start]);
    if (mora_len == 1 && first == 0x3066u) {
        ja_try_aspectual(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len);
        return true;
    }
    if (mora_len == 1 && first == 0x305Fu) {
        if (*pos < n && is_kana_unit(&u[*pos])) {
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
        if (ja_match_hira_seq(t, u, n, *pos, TTA, 2)) {
            (void)ja_absorb_units(u, pos, 2u, kbuf, kana_len);
        } else if (ja_match_hira_seq(t, u, n, *pos, TTE, 2)) {
            (void)ja_absorb_units(u, pos, 2u, kbuf, kana_len);
            ja_try_aspectual(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len);
        } else if (ja_match_hira_seq(t, u, n, *pos, U_SEQ, 1)) {
            (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        }
        return true;
    }
    return false;
}

static bool ja_coalesce_step1_one(const fold_tables *t, const fold_unit *u, size_t n, const char *raw_keys,
                                  const size_t *raw_off, const char *keys, const size_t *offsets, size_t *pos,
                                  fold_unit *kbuf, size_t *kana_len, bool *out_stop) {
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

    size_t clen = ja_match_hira_table(t, u, n, *pos, SIMPLE_CONT, sizeof SIMPLE_CONT / sizeof SIMPLE_CONT[0]);
    if (clen > 0) {
        (void)ja_absorb_units(u, pos, clen, kbuf, kana_len);
        *out_stop = false;
        return true;
    }
    if (ja_match_hira_seq(t, u, n, *pos, KEREBA, 3)) {
        (void)ja_absorb_units(u, pos, 3u, kbuf, kana_len);
        *out_stop = true;
        return true;
    }
    if (ja_match_hira_seq(t, u, n, *pos, NAKU, 2)) {
        (void)ja_absorb_units(u, pos, 2u, kbuf, kana_len);
        *out_stop = !(*pos < n && is_kana_unit(&u[*pos]) && kana_hira_cp(t, &u[*pos]) == 0x3066u);
        return true;
    }
    if (ja_match_hira_seq(t, u, n, *pos, CHA, 2) || ja_match_hira_seq(t, u, n, *pos, JA, 2)) {
        if (ja_match_hira_seq(t, u, n, *pos + 2, TTA, 2)) {
            (void)ja_absorb_units(u, pos, 4u, kbuf, kana_len);
            *out_stop = true;
            return true;
        }
        if (ja_match_hira_seq(t, u, n, *pos + 2, TTE, 2)) {
            (void)ja_absorb_units(u, pos, 4u, kbuf, kana_len);
            ja_try_aspectual(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len);
            *out_stop = true;
            return true;
        }
        if (ja_match_hira_seq(t, u, n, *pos + 2, U_SEQ, 1)) {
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
        ja_try_aspectual(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len);
        *out_stop = true;
        return true;
    }
    return false;
}

static void ja_coalesce_oku_tail(const fold_tables *t, const fold_unit *u, size_t n, const char *raw_keys,
                                 const size_t *raw_off, const char *keys, const size_t *offsets, size_t *pos,
                                 fold_unit *kbuf, size_t *kana_len) {
    if (ja_coalesce_step0(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len)) {
        return;
    }
    for (int step = 0; step < 2; ++step) {
        if (*pos >= n || !is_kana_unit(&u[*pos]) ||
            ja_starts_word_or_name(t, raw_keys, raw_off, keys, offsets, n, *pos)) {
            break;
        }
        bool stop = false;
        if (!ja_coalesce_step1_one(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len, &stop)) {
            break;
        }
        if (stop) {
            return;
        }
    }
    if (*kana_len >= 2 && kana_hira_cp(t, &kbuf[*kana_len - 2]) == 0x306Au &&
        kana_hira_cp(t, &kbuf[*kana_len - 1]) == 0x304Fu && *pos < n && is_kana_unit(&u[*pos]) &&
        kana_hira_cp(t, &u[*pos]) == 0x3066u && !ja_starts_word_or_name(t, raw_keys, raw_off, keys, offsets, n, *pos)) {
        (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        ja_try_aspectual(t, u, n, raw_keys, raw_off, keys, offsets, pos, kbuf, kana_len);
        return;
    }
    if (*pos < n && is_kana_unit(&u[*pos]) && !ja_starts_word_or_name(t, raw_keys, raw_off, keys, offsets, n, *pos)) {
        size_t tlen = ja_match_hira_table(t, u, n, *pos, JA_TERMINALS, sizeof JA_TERMINALS / sizeof JA_TERMINALS[0]);
        if (tlen > 0) {
            (void)ja_absorb_units(u, pos, tlen, kbuf, kana_len);
        } else if (kana_hira_cp(t, &u[*pos]) == 0x3060u && *kana_len > 0 &&
                   is_onbin_prev(kana_hira_cp(t, &kbuf[*kana_len - 1]))) {
            (void)ja_absorb_units(u, pos, 1u, kbuf, kana_len);
        }
    }
    if (*kana_len > 0 && kana_hira_cp(t, &kbuf[*kana_len - 1]) == 0x3063u) {
        (void)ja_absorb_mora(t, u, n, pos, kbuf, kana_len);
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

static size_t ja_emit_okurigana(const fold_ctx *ctx, const fold_ja_okurigana *oku, const fold_unit *u, size_t n,
                                const char *raw_keys, const size_t *raw_off, const char *keys, const size_t *offsets,
                                size_t j, size_t olen, int style, size_t run_start, fold_out *out) {
    const fold_tables *t = ctx->tables;
    fold_str chosen = ja_pick_reading(ctx, oku->reading, oku->alternate, u[j].src);
    fold_str_view view = fold_pool_view(t, chosen);
    uint32_t r_cps[KANA_READING_CAP];
    size_t count = 0;
    size_t vpos = 0;
    while (vpos < view.len && count < KANA_READING_CAP) {
        uint32_t cp = 0;
        size_t step = fold_internal_decode_utf8(view.data, view.len, vpos, &cp);
        if (step == 0) {
            break;
        }
        r_cps[count++] = cp;
        vpos += step;
    }
    fold_unit kbuf[KANA_READING_CAP];
    size_t kana_len = count;
    for (size_t r = 0; r < count; ++r) {
        size_t src_idx = j + ((2u * r + 1u) * olen) / (2u * count);
        kbuf[r] = (fold_unit){
            .cp = r_cps[r],
            .entry = fold_internal_entry_for(t, r_cps[r]),
            .src = u[src_idx].src,
        };
    }
    size_t pos = j + olen;
    ja_coalesce_oku_tail(t, u, n, raw_keys, raw_off, keys, offsets, &pos, kbuf, &kana_len);
    if ((ctx->pinyin == NULL || !ctx->pinyin->counting) && kana_len > 0) {
        space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
        fold_internal_kana(ctx, kbuf, kana_len, style, out);
        end_token_space(out, mark);
    }
    return pos - j;
}

static bool ja_pure_han_covered(const fold_tables *t, const char *keys, const size_t *offsets, size_t n) {
    for (size_t j = 0; j < n;) {
        fold_word w;
        size_t wlen = 0;
        if (!ja_find_word_or_name(t, keys, offsets, n, j, &w, &wlen)) {
            return false;
        }
        j += wlen;
    }
    return true;
}

static void emit_japanese_pure_han(const fold_ctx *ctx, const fold_unit *u, const uint32_t *cps, const char *keys,
                                   const size_t *offsets, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool emit = ctx->pinyin == NULL || !ctx->pinyin->counting;
    size_t run_start = out->len;
    if (n == 1) {
        fold_word w;
        size_t wlen = 0;
        if (ja_find_word_or_name(t, keys, offsets, n, 0, &w, &wlen)) {
            fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[0].src);
            if (emit) {
                emit_kana_reading(ctx, chosen, u, 0, 1u, style, out);
            }
            return;
        }
        fold_ja_kanji jkan;
        if (is_han_entry(fold_internal_entry_for(t, cps[0])) && fold_internal_ja_kanji(t, cps[0], &jkan) &&
            (jkan.cp & FOLD_JA_KANJI_STANDALONE_BIT) != 0u) {
            fold_str chosen = ja_pick_reading(ctx, jkan.reading, jkan.alternate, u[0].src);
            if (emit) {
                emit_kana_reading(ctx, chosen, u, 0, 1u, style, out);
            }
            return;
        }
        if (emit) {
            emit_surface(t, cps[0], u[0].src, out);
        }
        return;
    }
    if (!ja_pure_han_covered(t, keys, offsets, n)) {
        if (emit) {
            for (size_t k = 0; k < n; ++k) {
                emit_surface(t, cps[k], u[k].src, out);
            }
        }
        return;
    }
    for (size_t j = 0; j < n;) {
        fold_word w;
        size_t wlen = 0;
        (void)ja_find_word_or_name(t, keys, offsets, n, j, &w, &wlen);
        fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[j].src);
        if (emit) {
            space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
            emit_kana_reading(ctx, chosen, u, j, wlen, style, out);
            end_token_space(out, mark);
        }
        j += wlen;
    }
}

static void emit_japanese_run_body(const fold_ctx *ctx, const fold_unit *u, const uint32_t *cps, const char *raw_keys,
                                   const size_t *raw_off, const char *keys, const size_t *offsets, size_t n, int style,
                                   fold_out *out) {
    const fold_tables *t = ctx->tables;
    bool emit = ctx->pinyin == NULL || !ctx->pinyin->counting;
    size_t run_start = out->len;
    for (size_t j = 0; j < n;) {
        fold_word w;
        size_t wlen = 0;
        if (ja_find_word_or_name_with_raw(t, raw_keys, raw_off, keys, offsets, n, j, &w, &wlen)) {
            fold_str chosen = ja_pick_reading(ctx, w.value, w.alternate, u[j].src);
            if (emit) {
                space_mark mark = begin_token_space(ctx, out, run_start, u[j].src);
                emit_kana_reading(ctx, chosen, u, j, wlen, style, out);
                end_token_space(out, mark);
            }
            j += wlen;
            continue;
        }
        fold_ja_okurigana oku;
        size_t olen = 0;
        if (ja_find_okurigana(t, u, cps, keys, offsets, n, j, &oku, &olen)) {
            j += ja_emit_okurigana(ctx, &oku, u, n, raw_keys, raw_off, keys, offsets, j, olen, style, run_start, out);
            continue;
        }
        fold_ja_kanji jkan;
        if (is_han_entry(fold_internal_entry_for(t, cps[j])) && fold_internal_ja_kanji(t, cps[j], &jkan)) {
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
            while (j + klen < n && is_kana_unit(&u[j + klen])) {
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
            emit_surface(t, cps[j], u[j].src, out);
            end_token_space(out, mark);
        }
        ++j;
    }
}

void fold_internal_japanese_run(const fold_ctx *ctx, const fold_unit *u, size_t n, int style, fold_out *out) {
    const fold_tables *t = ctx->tables;
    uint32_t cp_stack[HAN_STACK_CAP] = {0};
    char key_stack[HAN_STACK_CAP * 8];
    size_t off_stack[(HAN_STACK_CAP + 1) * 2];

    uint32_t *cps = cp_stack;
    char *keys = key_stack;
    char *raw_keys = key_stack + HAN_STACK_CAP * 4;
    size_t *offsets = off_stack;
    size_t *raw_off = off_stack + HAN_STACK_CAP + 1;
    size_t cp_bytes = 0;
    size_t key_bytes = 0;
    size_t off_bytes = 0;

    if (n > HAN_STACK_CAP) {
        if (n > SIZE_MAX / sizeof *cps || n > SIZE_MAX / 8u || n + 1u > SIZE_MAX / (2u * sizeof *offsets)) {
            out->status = FOLD_OVERFLOW;
            return;
        }
        cp_bytes = n * sizeof *cps;
        key_bytes = n * 8u;
        off_bytes = (n + 1u) * 2u * sizeof *offsets;
        cps = fold_internal_alloc(ctx->alloc, cp_bytes, alignof(uint32_t));
        keys = fold_internal_alloc(ctx->alloc, key_bytes, 1);
        offsets = fold_internal_alloc(ctx->alloc, off_bytes, alignof(size_t));
        if (cps == NULL || keys == NULL || offsets == NULL) {
            out->status = FOLD_NO_MEMORY;
            goto cleanup;
        }
        raw_keys = keys + n * 4u;
        raw_off = offsets + n + 1u;
    }

    bool has_iter = false;
    bool has_kana = false;
    size_t key_len = 0;
    size_t raw_len = 0;
    for (size_t k = 0; k < n; ++k) {
        if (is_kana_unit(&u[k])) {
            has_kana = true;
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
        offsets[k] = key_len;
        key_len += fold_internal_encode_utf8(cp, keys + key_len);
        raw_off[k] = raw_len;
        raw_len += fold_internal_encode_utf8(raw_cp, raw_keys + raw_len);
    }
    offsets[n] = key_len;
    raw_off[n] = raw_len;

    bool has_ja_context = (ctx->mask & fold_mask_of(FOLD_SCRIPT_KANA)) != 0u || has_iter || has_kana;
    if (has_ja_context) {
        emit_japanese_run_body(ctx, u, cps, has_iter ? raw_keys : NULL, has_iter ? raw_off : NULL, keys, offsets, n,
                               style, out);
    } else {
        emit_japanese_pure_han(ctx, u, cps, keys, offsets, n, style, out);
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
