#include "fold_internal.h"

#include <limits.h>
#ifndef FOLD_FREESTANDING
#include <stdlib.h>
#else
void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (size_t i = 0; i < n; ++i) {
        d[i] = s[i];
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    unsigned char *d = dst;
    const unsigned char *s = src;
    if (d < s) {
        for (size_t i = 0; i < n; ++i) {
            d[i] = s[i];
        }
    } else if (d > s) {
        for (size_t i = n; i-- > 0;) {
            d[i] = s[i];
        }
    }
    return dst;
}

void *memset(void *dst, int c, size_t n) {
    unsigned char *d = dst;
    unsigned char v = (unsigned char)c;
    for (size_t i = 0; i < n; ++i) {
        d[i] = v;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *pa = a;
    const unsigned char *pb = b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) {
            return pa[i] < pb[i] ? -1 : 1;
        }
    }
    return 0;
}

void *memchr(const void *s, int c, size_t n) {
    const unsigned char *p = s;
    unsigned char v = (unsigned char)c;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == v) {
            return (void *)(uintptr_t)(p + i);
        }
    }
    return NULL;
}
#endif

static size_t align_padding(const unsigned char *base, size_t offset, size_t align) {
    if (align <= 1 || (align & (align - 1)) != 0) {
        return 0;
    }
    size_t mask = align - 1;
#ifdef UINTPTR_MAX
    uintptr_t addr = (uintptr_t)base + offset;
    return (align - (size_t)(addr & mask)) & mask;
#else
    (void)base;
    return (align - (offset & mask)) & mask;
#endif
}

static void *arena_alloc(void *user, size_t size, size_t align) {
    fold_arena *arena = user;
    if (arena == NULL || arena->buffer == NULL || arena->offset > arena->capacity) {
        return NULL;
    }
    size_t pad = align_padding(arena->buffer, arena->offset, align);
    if (pad > arena->capacity - arena->offset) {
        return NULL;
    }
    size_t start = arena->offset + pad;
    if (size > arena->capacity - start) {
        return NULL;
    }
    arena->offset = start + size;
    return arena->buffer + start;
}

static void *arena_realloc(void *user, void *ptr, size_t old_size, size_t new_size, size_t align) {
    if (new_size == 0) {
        return NULL;
    }
    if (ptr == NULL) {
        return arena_alloc(user, new_size, align);
    }
    if (new_size <= old_size) {
        return ptr;
    }
    fold_arena *arena = user;
    if (arena != NULL && arena->buffer != NULL) {
        unsigned char *p = ptr;
        if (p >= arena->buffer && (size_t)(p - arena->buffer) <= arena->offset) {
            size_t start = (size_t)(p - arena->buffer);
            if (old_size <= arena->offset - start && start + old_size == arena->offset) {
                size_t delta = new_size - old_size;
                if (delta <= arena->capacity - arena->offset) {
                    arena->offset += delta;
                    return ptr;
                }
                return NULL;
            }
        }
    }
    void *next = arena_alloc(user, new_size, align);
    if (next == NULL) {
        return NULL;
    }
    if (old_size > 0) {
        memcpy(next, ptr, old_size);
    }
    return next;
}

static void arena_free(void *user, void *ptr, size_t old_size, size_t align) {
    (void)user;
    (void)ptr;
    (void)old_size;
    (void)align;
}

fold_allocator fold_arena_allocator(fold_arena *arena, unsigned char *buffer, size_t capacity) {
    if (arena != NULL) {
        arena->buffer = buffer;
        arena->capacity = buffer != NULL ? capacity : 0;
        arena->offset = 0;
    }
    fold_allocator alloc = {
        .alloc = arena_alloc,
        .realloc = arena_realloc,
        .free = arena_free,
        .user = arena,
    };
    return alloc;
}

void fold_arena_reset(fold_arena *arena) {
    if (arena != NULL) {
        arena->offset = 0;
    }
}

#ifndef FOLD_FREESTANDING
static void *hosted_alloc(void *user, size_t size, size_t align) {
    (void)user;
    (void)align;
    return malloc(size > 0 ? size : 1);
}

static void *hosted_realloc(void *user, void *ptr, size_t old_size, size_t new_size, size_t align) {
    (void)user;
    (void)old_size;
    (void)align;
    if (new_size == 0) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, new_size);
}

static void hosted_free(void *user, void *ptr, size_t old_size, size_t align) {
    (void)user;
    (void)old_size;
    (void)align;
    free(ptr);
}
#endif

fold_status fold_internal_resolve_alloc(const fold_allocator *alloc, fold_allocator *out) {
    if (out == NULL) {
        return FOLD_INVALID_ARGUMENT;
    }
    if (alloc != NULL) {
        if (alloc->alloc == NULL || alloc->free == NULL) {
            return FOLD_INVALID_ARGUMENT;
        }
        *out = *alloc;
        return FOLD_OK;
    }
#ifdef FOLD_FREESTANDING
    return FOLD_NO_ALLOCATOR;
#else
    *out = (fold_allocator){
        .alloc = hosted_alloc,
        .realloc = hosted_realloc,
        .free = hosted_free,
        .user = NULL,
    };
    return FOLD_OK;
#endif
}

void *fold_internal_alloc(const fold_allocator *alloc, size_t size, size_t align) {
    assert(alloc != NULL && alloc->alloc != NULL);
    return alloc->alloc(alloc->user, size, align);
}

void *fold_internal_realloc(const fold_allocator *alloc, void *ptr, size_t old_size, size_t new_size, size_t align) {
    assert(alloc != NULL && alloc->alloc != NULL && alloc->free != NULL);
    if (alloc->realloc != NULL) {
        return alloc->realloc(alloc->user, ptr, old_size, new_size, align);
    }
    if (new_size == 0) {
        if (ptr != NULL) {
            alloc->free(alloc->user, ptr, old_size, align);
        }
        return NULL;
    }
    void *next = alloc->alloc(alloc->user, new_size, align);
    if (next == NULL) {
        return NULL;
    }
    if (ptr != NULL) {
        size_t copy_len = old_size < new_size ? old_size : new_size;
        if (copy_len > 0) {
            memcpy(next, ptr, copy_len);
        }
        alloc->free(alloc->user, ptr, old_size, align);
    }
    return next;
}

void fold_internal_free(const fold_allocator *alloc, void *ptr, size_t old_size, size_t align) {
    assert(alloc != NULL && alloc->free != NULL);
    if (ptr != NULL) {
        alloc->free(alloc->user, ptr, old_size, align);
    }
}

size_t fold_internal_decode_utf8(const char *src, size_t len, size_t pos, uint32_t *out_cp) {
    if (pos >= len) {
        *out_cp = 0;
        return 0;
    }
    const unsigned char *bytes = (const unsigned char *)src;
    unsigned char b0 = bytes[pos];
    if (b0 <= 0x7Fu) {
        *out_cp = b0;
        return 1;
    }
    if (b0 >= 0xC2u && b0 <= 0xDFu && pos + 1 < len) {
        unsigned char b1 = bytes[pos + 1];
        if ((b1 & 0xC0u) == 0x80u) {
            *out_cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
            return 2;
        }
    } else if (b0 >= 0xE0u && b0 <= 0xEFu && pos + 2 < len) {
        unsigned char b1 = bytes[pos + 1];
        unsigned char b2 = bytes[pos + 2];
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && !(b0 == 0xE0u && b1 < 0xA0u) &&
            !(b0 == 0xEDu && b1 >= 0xA0u)) {
            *out_cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(b1 & 0x3Fu) << 6) | (uint32_t)(b2 & 0x3Fu);
            return 3;
        }
    } else if (b0 >= 0xF0u && b0 <= 0xF4u && pos + 3 < len) {
        unsigned char b1 = bytes[pos + 1];
        unsigned char b2 = bytes[pos + 2];
        unsigned char b3 = bytes[pos + 3];
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u && !(b0 == 0xF0u && b1 < 0x90u) &&
            !(b0 == 0xF4u && b1 > 0x8Fu)) {
            *out_cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3Fu) << 12) | ((uint32_t)(b2 & 0x3Fu) << 6) |
                      (uint32_t)(b3 & 0x3Fu);
            return 4;
        }
    }
    *out_cp = 0xFFFDu;
    return 1;
}

size_t fold_internal_encode_utf8(uint32_t cp, char out[4]) {
    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        cp = 0xFFFDu;
    }
    if (cp <= 0x7Fu) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp <= 0x7FFu) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp <= 0xFFFFu) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}

bool fold_internal_is_unicode_space(uint32_t cp) {
    return (cp >= 0x09u && cp <= 0x0Du) || cp == 0x20u || cp == 0x85u || cp == 0xA0u || cp == 0x1680u ||
           (cp >= 0x2000u && cp <= 0x200Au) || cp == 0x2028u || cp == 0x2029u || cp == 0x202Fu || cp == 0x205Fu ||
           cp == 0x3000u;
}

bool fold_internal_is_ascii_dropped(unsigned char c) {
    return (c < 0x20u && (c < 0x09u || c > 0x0Du)) || c == 0x7Fu;
}

static bool out_grow_text(fold_out *out, size_t extra) {
    if (out->status != FOLD_OK) {
        return false;
    }
    if (extra > SIZE_MAX - 1 || out->len > SIZE_MAX - 1 - extra) {
        out->status = FOLD_OVERFLOW;
        return false;
    }
    size_t needed = out->len + extra + 1;
    if (needed <= out->cap) {
        return true;
    }
    size_t next_cap = out->cap > 0 ? out->cap : 32;
    while (next_cap < needed) {
        if (next_cap > SIZE_MAX / 2) {
            next_cap = needed;
            break;
        }
        next_cap *= 2;
    }
    char *next = fold_internal_realloc(out->alloc, out->text, out->cap, next_cap, 1);
    if (next == NULL) {
        out->status = FOLD_NO_MEMORY;
        return false;
    }
    out->text = next;
    out->cap = next_cap;
    return true;
}

static bool out_grow_idx(fold_out *out, size_t extra) {
    if (!out->with_index) {
        return true;
    }
    if (out->status != FOLD_OK) {
        return false;
    }
    if (extra > SIZE_MAX - out->idx_len) {
        out->status = FOLD_OVERFLOW;
        return false;
    }
    size_t needed = out->idx_len + extra;
    if (needed <= out->idx_cap) {
        return true;
    }
    if (needed > SIZE_MAX / sizeof(uint32_t)) {
        out->status = FOLD_OVERFLOW;
        return false;
    }
    size_t next_cap = out->idx_cap > 0 ? out->idx_cap : 32;
    while (next_cap < needed) {
        if (next_cap > (SIZE_MAX / sizeof(uint32_t)) / 2) {
            next_cap = needed;
            break;
        }
        next_cap *= 2;
    }
    uint32_t *next = fold_internal_realloc(out->alloc, out->src_index, out->idx_cap * sizeof(uint32_t),
                                           next_cap * sizeof(uint32_t), alignof(uint32_t));
    if (next == NULL) {
        out->status = FOLD_NO_MEMORY;
        return false;
    }
    out->src_index = next;
    out->idx_cap = next_cap;
    return true;
}

void fold_internal_out_init(fold_out *out, const fold_allocator *alloc, bool with_index, size_t hint) {
    *out = (fold_out){
        .alloc = alloc,
        .with_index = with_index,
        .status = FOLD_OK,
    };
    if (hint > 0) {
        if (out_grow_text(out, hint)) {
            (void)out_grow_idx(out, hint);
        }
    }
}

void fold_internal_out_deinit(fold_out *out) {
    if (out->alloc != NULL) {
        fold_internal_free(out->alloc, out->text, out->cap, 1);
        fold_internal_free(out->alloc, out->src_index, out->idx_cap * sizeof(uint32_t), alignof(uint32_t));
    }
    *out = (fold_out){0};
}

bool fold_internal_out_put_cp(fold_out *out, uint32_t cp, uint32_t src) {
    char encoded[4];
    size_t n = fold_internal_encode_utf8(cp, encoded);
    if (!out_grow_text(out, n) || !out_grow_idx(out, 1)) {
        return false;
    }
    memcpy(out->text + out->len, encoded, n);
    out->len += n;
    if (out->with_index) {
        out->src_index[out->idx_len++] = src;
    }
    return true;
}

bool fold_internal_out_put_bytes(fold_out *out, const char *data, size_t len, uint32_t src) {
    if (out->status != FOLD_OK) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (!out_grow_text(out, len)) {
        return false;
    }
    size_t scalars = 0;
    if (out->with_index) {
        size_t pos = 0;
        while (pos < len) {
            uint32_t cp = 0;
            pos += fold_internal_decode_utf8(data, len, pos, &cp);
            scalars++;
        }
        if (!out_grow_idx(out, scalars)) {
            return false;
        }
    }
    memcpy(out->text + out->len, data, len);
    out->len += len;
    if (out->with_index) {
        for (size_t k = 0; k < scalars; k++) {
            out->src_index[out->idx_len++] = src;
        }
    }
    return true;
}

bool fold_internal_out_put_str(fold_out *out, const fold_tables *t, fold_str s, uint32_t src) {
    fold_str_view v = fold_pool_view(t, s);
    return fold_internal_out_put_bytes(out, v.data, v.len, src);
}

bool fold_internal_out_put_ascii(fold_out *out, const uint32_t *cps, size_t n, uint32_t src, bool sequential) {
    if (out->status != FOLD_OK) {
        return false;
    }
    if (n == 0) {
        return true;
    }
    if (!out_grow_text(out, n) || !out_grow_idx(out, n)) {
        return false;
    }
    for (size_t k = 0; k < n; k++) {
        unsigned char c = (unsigned char)cps[k];
        if (fold_internal_is_ascii_dropped(c)) {
            continue;
        }
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c + 0x20u);
        }
        out->text[out->len++] = (char)c;
        if (out->with_index) {
            out->src_index[out->idx_len++] = sequential ? (src + (uint32_t)k) : src;
        }
    }
    return true;
}

uint32_t fold_internal_out_last_ascii(const fold_out *out) {
    if (out->len == 0) {
        return 0;
    }
    unsigned char c = (unsigned char)out->text[out->len - 1];
    return c < 0x80u ? (uint32_t)c : 0u;
}

fold_status fold_internal_out_take(fold_out *out, fold_result *res) {
    if (out->status != FOLD_OK) {
        fold_status st = out->status;
        fold_internal_out_deinit(out);
        return st;
    }
    if (!out_grow_text(out, 0)) {
        fold_status st = out->status;
        fold_internal_out_deinit(out);
        return st;
    }
    out->text[out->len] = '\0';
    *res = (fold_result){
        .text = out->text,
        .text_len = out->len,
        .text_cap = out->cap,
        .src_index = out->src_index,
        .src_index_len = out->idx_len,
        .src_index_cap = out->idx_cap,
    };
    *out = (fold_out){0};
    return FOLD_OK;
}

void fold_result_free(const fold_allocator *alloc, fold_result *res) {
    if (res == NULL) {
        return;
    }
    fold_allocator resolved = {0};
    if (fold_internal_resolve_alloc(alloc, &resolved) == FOLD_OK) {
        fold_internal_free(&resolved, res->text, res->text_cap, 1);
        fold_internal_free(&resolved, res->src_index, res->src_index_cap * sizeof(uint32_t), alignof(uint32_t));
    }
    *res = (fold_result){0};
}

void fold_all_free(const fold_allocator *alloc, fold_all_result *res) {
    if (res == NULL) {
        return;
    }
    fold_allocator resolved = {0};
    if (fold_internal_resolve_alloc(alloc, &resolved) == FOLD_OK) {
        for (size_t i = 0; i < res->count; i++) {
            fold_result_free(&resolved, &res->items[i]);
        }
        fold_internal_free(&resolved, res->items, res->capacity * sizeof(fold_result), alignof(fold_result));
    }
    *res = (fold_all_result){0};
}
