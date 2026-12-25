#include "fold_internal.h"

typedef struct u32_vec {
    const fold_allocator *alloc;
    uint32_t *data;
    size_t len;
    size_t cap;
} u32_vec;

static void u32_vec_free(u32_vec *v) {
    if (v->alloc != NULL) {
        fold_internal_free(v->alloc, v->data, v->cap * sizeof(uint32_t), alignof(uint32_t));
    }
    *v = (u32_vec){0};
}

static bool u32_vec_reserve(u32_vec *v, size_t extra) {
    if (extra > SIZE_MAX - v->len) {
        return false;
    }
    size_t needed = v->len + extra;
    if (needed <= v->cap) {
        return true;
    }
    if (needed > SIZE_MAX / sizeof(uint32_t)) {
        return false;
    }
    size_t next_cap = v->cap > 0 ? v->cap : 32;
    while (next_cap < needed) {
        if (next_cap > (SIZE_MAX / sizeof(uint32_t)) / 2) {
            next_cap = needed;
            break;
        }
        next_cap *= 2;
    }
    uint32_t *next = fold_internal_realloc(v->alloc, v->data, v->cap * sizeof(uint32_t), next_cap * sizeof(uint32_t),
                                           alignof(uint32_t));
    if (next == NULL) {
        return false;
    }
    v->data = next;
    v->cap = next_cap;
    return true;
}

static bool u32_vec_push(u32_vec *v, uint32_t val) {
    if (!u32_vec_reserve(v, 1)) {
        return false;
    }
    v->data[v->len++] = val;
    return true;
}

static bool u32_vec_shrink(u32_vec *v) {
    if (v->len == v->cap) {
        return true;
    }
    if (v->len == 0) {
        fold_internal_free(v->alloc, v->data, v->cap * sizeof(uint32_t), alignof(uint32_t));
        v->data = NULL;
        v->cap = 0;
        return true;
    }
    uint32_t *next = fold_internal_realloc(v->alloc, v->data, v->cap * sizeof(uint32_t), v->len * sizeof(uint32_t),
                                           alignof(uint32_t));
    if (next == NULL) {
        return false;
    }
    v->data = next;
    v->cap = v->len;
    return true;
}

uint32_t fold_internal_combining_class(const fold_tables *t, uint32_t cp) {
    if (cp < 0x0300u) {
        return 0;
    }
    const fold_section *sec = &t->ccc_runs;
    uint32_t lo = 0;
    uint32_t hi = sec->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        uint32_t last = fold_read_u32(sec->data, (size_t)mid * 12u + 4u);
        if (last < cp) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if (lo < sec->count) {
        const unsigned char *p = sec->data + (size_t)lo * 12u;
        if (fold_read_u32(p, 0) <= cp) {
            return fold_read_u32(p, 8);
        }
    }
    return 0;
}

static uint32_t compose_pair(const fold_tables *t, uint32_t first, uint32_t second) {
    if (first >= 0x1100u && first <= 0x1112u && second >= 0x1161u && second <= 0x1175u) {
        return 0xAC00u + ((first - 0x1100u) * 21u + (second - 0x1161u)) * 28u;
    }
    if (first >= 0xAC00u && first <= 0xD7A3u && (first - 0xAC00u) % 28u == 0u && second >= 0x11A8u &&
        second <= 0x11C2u) {
        return first + (second - 0x11A7u);
    }
    const fold_section *sec = &t->ccmp;
    uint32_t lo = 0;
    uint32_t hi = sec->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        const unsigned char *p = sec->data + (size_t)mid * 12u;
        uint32_t a = fold_read_u32(p, 0);
        uint32_t b = fold_read_u32(p, 4);
        if (a < first || (a == first && b < second)) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if (lo < sec->count) {
        const unsigned char *p = sec->data + (size_t)lo * 12u;
        if (fold_read_u32(p, 0) == first && fold_read_u32(p, 4) == second) {
            return fold_read_u32(p, 8);
        }
    }
    return 0;
}

static bool append_canonical_decomp(const fold_tables *t, uint32_t cp, u32_vec *dst) {
    if (cp >= 0xAC00u && cp <= 0xD7A3u) {
        uint32_t idx = cp - 0xAC00u;
        uint32_t l = 0x1100u + idx / (21u * 28u);
        uint32_t v = 0x1161u + (idx % (21u * 28u)) / 28u;
        uint32_t tr = idx % 28u;
        if (!u32_vec_push(dst, l) || !u32_vec_push(dst, v)) {
            return false;
        }
        if (tr != 0u && !u32_vec_push(dst, 0x11A7u + tr)) {
            return false;
        }
        return true;
    }
    const fold_section *sec = &t->cdec;
    uint32_t lo = 0;
    uint32_t hi = sec->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        uint32_t cur = fold_read_u32(sec->data, (size_t)mid * 12u);
        if (cur < cp) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if (lo < sec->count) {
        const unsigned char *p = sec->data + (size_t)lo * 12u;
        if (fold_read_u32(p, 0) == cp) {
            uint32_t first = fold_read_u32(p, 4);
            uint32_t count = fold_read_u32(p, 8);
            if (!u32_vec_reserve(dst, count)) {
                return false;
            }
            for (uint32_t k = 0; k < count; k++) {
                dst->data[dst->len++] = fold_read_u32(t->cdcp.data, (size_t)(first + k) * 4u);
            }
            return true;
        }
    }
    return u32_vec_push(dst, cp);
}

enum {
    CCC_COUNT = 256,
    REORDER_INSERTION_MAX = 32,
};

static void insertion_sort_marks(const fold_tables *t, uint32_t *marks, size_t n) {
    for (size_t k = 1; k < n; k++) {
        uint32_t key = marks[k];
        uint32_t key_ccc = fold_internal_combining_class(t, key);
        size_t m = k;
        while (m > 0 && fold_internal_combining_class(t, marks[m - 1]) > key_ccc) {
            marks[m] = marks[m - 1];
            m--;
        }
        marks[m] = key;
    }
}

/* Stable counting sort by combining class; tmp holds n scalars. */
static void counting_sort_marks(const fold_tables *t, uint32_t *marks, uint32_t *tmp, size_t n) {
    size_t starts[CCC_COUNT + 1] = {0};
    for (size_t k = 0; k < n; k++) {
        starts[(fold_internal_combining_class(t, marks[k]) & 0xFFu) + 1u]++;
    }
    for (size_t c = 1; c <= CCC_COUNT; c++) {
        starts[c] += starts[c - 1];
    }
    for (size_t k = 0; k < n; k++) {
        tmp[starts[fold_internal_combining_class(t, marks[k]) & 0xFFu]++] = marks[k];
    }
    memcpy(marks, tmp, n * sizeof *marks);
}

static bool canonical_reorder(const fold_tables *t, u32_vec *v) {
    size_t i = 0;
    while (i < v->len) {
        if (fold_internal_combining_class(t, v->data[i]) == 0u) {
            i++;
            continue;
        }
        size_t j = i + 1;
        while (j < v->len && fold_internal_combining_class(t, v->data[j]) != 0u) {
            j++;
        }
        size_t run = j - i;
        if (run <= REORDER_INSERTION_MAX) {
            insertion_sort_marks(t, v->data + i, run);
        } else {
            if (!u32_vec_reserve(v, run)) {
                return false;
            }
            counting_sort_marks(t, v->data + i, v->data + v->len, run);
        }
        i = j;
    }
    return true;
}

static size_t canonical_compose_inplace(const fold_tables *t, uint32_t *buf, size_t n) {
    if (n == 0) {
        return 0;
    }
    size_t write = 0;
    size_t starter_idx = 0;
    uint32_t last_ccc = fold_internal_combining_class(t, buf[0]) != 0u ? 256u : 0u;
    buf[write++] = buf[0];
    for (size_t i = 1; i < n; i++) {
        uint32_t c = buf[i];
        uint32_t cls = fold_internal_combining_class(t, c);
        uint32_t composite = (last_ccc == 0u || last_ccc < cls) ? compose_pair(t, buf[starter_idx], c) : 0u;
        if (composite != 0u) {
            buf[starter_idx] = composite;
        } else if (cls == 0u) {
            starter_idx = write;
            last_ccc = 0u;
            buf[write++] = c;
        } else {
            last_ccc = cls;
            buf[write++] = c;
        }
    }
    return write;
}

static bool nfc_slice(const fold_tables *t, const uint32_t *src, size_t n, u32_vec *scratch) {
    scratch->len = 0;
    for (size_t i = 0; i < n; i++) {
        if (!append_canonical_decomp(t, src[i], scratch)) {
            return false;
        }
    }
    if (!canonical_reorder(t, scratch)) {
        return false;
    }
    scratch->len = canonical_compose_inplace(t, scratch->data, scratch->len);
    return true;
}

bool fold_internal_needs_composition(const fold_tables *t, const uint32_t *cps, size_t len) {
    uint32_t prev_cls = 0;
    for (size_t i = 0; i < len; i++) {
        uint32_t cp = cps[i];
        if (cp < 0x0300u) {
            prev_cls = 0;
            continue;
        }
        if (fold_internal_normalizes(t, cp)) {
            return true;
        }
        uint32_t cls = fold_internal_combining_class(t, cp);
        if (cls != 0u && prev_cls > cls) {
            return true;
        }
        prev_cls = cls;
    }
    return false;
}

static size_t find_composable_span(const fold_tables *t, const uint32_t *cps, size_t len, size_t i, bool *composable) {
    uint32_t first = cps[i];
    size_t j = i + 1;
    bool changed = fold_internal_normalizes(t, first);
    uint32_t first_cls = fold_internal_combining_class(t, first);
    uint32_t prev_cls = first_cls != 0u ? first_cls : fold_internal_mark_led_class(t, first);
    uint32_t starter = prev_cls == 0u ? first : 0u;
    while (j < len) {
        uint32_t next = cps[j];
        uint32_t cls = fold_internal_combining_class(t, next);
        if (cls != 0u) {
            starter = 0u;
            changed = changed || fold_internal_normalizes(t, next) || prev_cls > cls;
            prev_cls = cls;
        } else {
            uint32_t led = fold_internal_mark_led_class(t, next);
            if (led != 0u) {
                starter = 0u;
                changed = true;
                prev_cls = led;
            } else {
                starter = fold_internal_compose_starters(t, starter, next);
                if (starter == 0u) {
                    break;
                }
                changed = true;
            }
        }
        j++;
    }
    *composable = changed;
    return j;
}

fold_status fold_internal_compose_cps(const fold_tables *t, const fold_allocator *alloc, const uint32_t *cps,
                                      size_t len, uint32_t **out_cps, uint32_t **out_map, size_t *out_len) {
    if (len == 0) {
        *out_cps = NULL;
        if (out_map != NULL) {
            *out_map = NULL;
        }
        *out_len = 0;
        return FOLD_OK;
    }
    if (out_map != NULL && len > UINT32_MAX) {
        return FOLD_CAPACITY;
    }

    u32_vec res = {.alloc = alloc};
    u32_vec map = {.alloc = alloc};
    u32_vec scratch = {.alloc = alloc};
    fold_status status = FOLD_NO_MEMORY;

    if (!u32_vec_reserve(&res, len) || (out_map != NULL && !u32_vec_reserve(&map, len))) {
        goto cleanup;
    }
    size_t i = 0;
    while (i < len) {
        bool composable = false;
        size_t j = find_composable_span(t, cps, len, i, &composable);
        if (composable) {
            if (!nfc_slice(t, cps + i, j - i, &scratch) || !u32_vec_reserve(&res, scratch.len) ||
                (out_map != NULL && !u32_vec_reserve(&map, scratch.len))) {
                goto cleanup;
            }
            if (scratch.len > 0) {
                memcpy(res.data + res.len, scratch.data, scratch.len * sizeof(uint32_t));
                res.len += scratch.len;
            }
            if (out_map != NULL) {
                for (size_t k = 0; k < scratch.len; k++) {
                    map.data[map.len++] = (uint32_t)i;
                }
            }
        } else {
            size_t span = j - i;
            if (!u32_vec_reserve(&res, span) || (out_map != NULL && !u32_vec_reserve(&map, span))) {
                goto cleanup;
            }
            memcpy(res.data + res.len, cps + i, span * sizeof(uint32_t));
            res.len += span;
            if (out_map != NULL) {
                for (size_t k = i; k < j; k++) {
                    map.data[map.len++] = (uint32_t)k;
                }
            }
        }
        i = j;
    }
    if (!u32_vec_shrink(&res) || (out_map != NULL && !u32_vec_shrink(&map))) {
        goto cleanup;
    }
    u32_vec_free(&scratch);
    *out_cps = res.data;
    if (out_map != NULL) {
        *out_map = map.data;
    }
    *out_len = res.len;
    return FOLD_OK;

cleanup:
    u32_vec_free(&scratch);
    u32_vec_free(&map);
    u32_vec_free(&res);
    return status;
}

fold_status fold_normalize_nfc(const fold_tables *tables, const fold_allocator *alloc, const char *src, size_t src_len,
                               fold_result *out) {
    if (out == NULL || (src == NULL && src_len > 0)) {
        return FOLD_INVALID_ARGUMENT;
    }
    fold_allocator resolved_alloc = {0};
    fold_status status = fold_internal_resolve_alloc(alloc, &resolved_alloc);
    if (status != FOLD_OK) {
        return status;
    }
    fold_tables storage = {0};
    const fold_tables *t = NULL;
    status = fold_internal_resolve_tables(tables, &storage, &t);
    if (status != FOLD_OK) {
        return status;
    }
    if (src_len == 0) {
        fold_out empty = {0};
        fold_internal_out_init(&empty, &resolved_alloc, false, 0);
        return fold_internal_out_take(&empty, out);
    }

    u32_vec decoded = {.alloc = &resolved_alloc};
    if (!u32_vec_reserve(&decoded, src_len)) {
        return FOLD_NO_MEMORY;
    }
    size_t pos = 0;
    while (pos < src_len) {
        uint32_t cp = 0;
        pos += fold_internal_decode_utf8(src, src_len, pos, &cp);
        if (!u32_vec_push(&decoded, cp)) {
            u32_vec_free(&decoded);
            return FOLD_NO_MEMORY;
        }
    }

    uint32_t *composed = NULL;
    size_t composed_len = 0;
    const uint32_t *final_cps = decoded.data;
    size_t final_len = decoded.len;
    if (fold_internal_needs_composition(t, decoded.data, decoded.len)) {
        status =
            fold_internal_compose_cps(t, &resolved_alloc, decoded.data, decoded.len, &composed, NULL, &composed_len);
        if (status != FOLD_OK) {
            u32_vec_free(&decoded);
            return status;
        }
        final_cps = composed;
        final_len = composed_len;
    }

    fold_out buf = {0};
    fold_internal_out_init(&buf, &resolved_alloc, false, src_len);
    for (size_t i = 0; i < final_len; i++) {
        if (!fold_internal_out_put_cp(&buf, final_cps[i], 0)) {
            break;
        }
    }
    status = fold_internal_out_take(&buf, out);
    fold_internal_free(&resolved_alloc, composed, composed_len * sizeof(uint32_t), alignof(uint32_t));
    u32_vec_free(&decoded);
    return status;
}
