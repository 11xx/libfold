/* libFuzzer target for the text entry points, with allocation-failure injection and exact free-size checks. */
#include "fold.h"
#include "fold_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    TEXT_CAP = 4096,
    MAX_ENCODED = 4,
};

typedef struct tracking {
    size_t live;
    size_t calls;
    size_t fail_at;
} tracking;

typedef struct block_header {
    _Alignas(max_align_t) size_t size;
    size_t align;
} block_header;

static void require(bool ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "fuzz_api: %s\n", what);
        abort();
    }
}

static void *tracked_alloc(void *user, size_t size, size_t align) {
    tracking *t = user;
    if (t->calls++ == t->fail_at) {
        return NULL;
    }
    block_header *h = malloc(sizeof *h + size);
    require(h != NULL, "host out of memory");
    *h = (block_header){.size = size, .align = align};
    t->live++;
    return h + 1;
}

static void tracked_free(void *user, void *ptr, size_t old_size, size_t align) {
    tracking *t = user;
    if (ptr == NULL) {
        return;
    }
    block_header *h = (block_header *)ptr - 1;
    require(h->size == old_size && h->align == align, "free with a size or alignment that differs from the allocation");
    t->live--;
    free(h);
}

static void *tracked_realloc(void *user, void *ptr, size_t old_size, size_t new_size, size_t align) {
    void *next = tracked_alloc(user, new_size, align);
    if (next != NULL && ptr != NULL) {
        memcpy(next, ptr, old_size < new_size ? old_size : new_size);
        tracked_free(user, ptr, old_size, align);
    }
    return next;
}

static size_t encode(uint32_t cp, char *out) {
    if (cp < 0x80u) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u) {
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

/* Two input bytes pick a 256-scalar page and a scalar in it, so inputs concentrate on assigned scripts. */
static size_t decode_input(const unsigned char *data, size_t size, bool raw, char *out) {
    static const uint32_t pages[] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x09,  0x0A,  0x0B,  0x0C,  0x0D,  0x0E,  0x0F,  0x10,
        0x11, 0x13, 0x17, 0x19, 0x1A, 0x1E, 0x1F, 0x20, 0x21,  0x30,  0x31,  0x4E,  0x51,  0x65,  0x79,  0x88,
        0xA9, 0xAA, 0xAC, 0xD7, 0xF9, 0xFB, 0xFE, 0xFF, 0x110, 0x114, 0x11A, 0x1E9, 0x200, 0x2F8, 0x300, 0xE01,
    };
    if (raw) {
        size_t len = size < TEXT_CAP ? size : TEXT_CAP;
        memcpy(out, data, len);
        return len;
    }
    size_t len = 0;
    for (size_t i = 0; i + 1 < size && len + MAX_ENCODED <= TEXT_CAP; i += 2) {
        uint32_t page = pages[data[i] % (sizeof pages / sizeof pages[0])];
        len += encode((page << 8) | data[i + 1], out + len);
    }
    return len;
}

static size_t scalar_count(const char *src, size_t len) {
    size_t count = 0;
    for (size_t pos = 0; pos < len; count++) {
        uint32_t cp = 0;
        pos += fold_internal_decode_utf8(src, len, pos, &cp);
    }
    return count;
}

/* src_scalars bounds every source index; it is unused when the result carries no map. */
static void check_result(const fold_result *r, size_t src_scalars, bool indexed) {
    require(r->text != NULL && r->text_len < r->text_cap && r->text[r->text_len] == '\0', "unterminated result");
    if (!indexed) {
        return;
    }
    size_t scalars = 0;
    for (size_t i = 0; i < r->text_len; i++) {
        scalars += ((unsigned char)r->text[i] & 0xC0u) != 0x80u;
    }
    require(scalars == r->src_index_len, "source index length differs from the scalar count");
    for (size_t i = 0; i < r->src_index_len; i++) {
        require(r->src_index[i] < src_scalars, "source index out of range");
    }
}

static void check_tokens(const fold_token_list *list, size_t src_scalars, size_t src_len) {
    for (size_t i = 0; i < list->count; i++) {
        const fold_token *token = &list->items[i];
        require(token->from < token->to && token->to <= list->last, "a token leads back");
        require(i == 0 || token[-1].from <= token->from, "tokens out of order");
        require(token->begin < token->end && token->end <= src_scalars, "token source out of range");
        require(token->byte_begin < token->byte_end && token->byte_end <= src_len, "token bytes out of range");
        require(token->text_len <= list->text_len && token->text <= list->text_len - token->text_len,
                "token letters out of range");
        require(token->conventions <= list->convention_count, "convention set out of range");
        require(token->styles <= list->style_count, "style set out of range");
        require(fold_styles_agree(fold_token_styles(list, token)), "a token no reading has");
    }
}

/* The table defaults, every convention, or a set that depends on the input. */
static fold_convention_set pick_conventions(unsigned choice, unsigned a, unsigned b) {
    fold_convention_set set = fold_conventions_all();
    uint64_t state = ((uint64_t)a << 8 | b) * UINT64_C(0x9E3779B97F4A7C15);
    for (size_t i = 0; i < sizeof set.bits / sizeof set.bits[0] && choice > 1u; i++) {
        state = (state ^ (state >> 29)) * UINT64_C(0xBF58476D1CE4E5B9);
        set.bits[i] &= choice == 2u ? state : state & (state >> 7) & (state >> 13);
    }
    return set;
}

/* Every way to ask for the primary fold agrees. */
static void check_primary(const char *src, size_t len, const fold_result *primary) {
    fold_result text = {0};
    require(fold_text(NULL, NULL, src, len, &text) == FOLD_OK, "fold_text failed");
    require(text.text_len == primary->text_len && memcmp(text.text, primary->text, text.text_len) == 0,
            "two primary folds differ");
    fold_result_free(NULL, &text);
}

int LLVMFuzzerTestOneInput(const unsigned char *data, size_t size);

int LLVMFuzzerTestOneInput(const unsigned char *data, size_t size) {
    if (size < 3) {
        return 0;
    }
    unsigned op = data[0];
    bool inject = (data[1] & 1u) != 0u;
    tracking track = {.fail_at = inject ? (size_t)(data[1] >> 1) + ((op & 32u) != 0u ? data[2] : 0u) : SIZE_MAX};
    fold_allocator alloc = {.alloc = tracked_alloc, .free = tracked_free, .user = &track};
    alloc.realloc = (size & 1u) != 0u ? tracked_realloc : NULL;
    fold_convention_set chosen = pick_conventions((op >> 3) & 3u, data[1], data[2]);
    fold_options some = {.conventions = &chosen};
    const fold_options *options = ((op >> 3) & 3u) != 0u ? &some : NULL;

    char text[TEXT_CAP];
    size_t len = decode_input(data + 3, size - 3, (op & 128u) != 0u, text);
    char *src = malloc(len > 0 ? len : 1u);
    require(src != NULL, "host out of memory");
    memcpy(src, text, len);

    fold_result res = {0};
    fold_all_result all = {0};
    fold_token_list tokens = {0};
    fold_census_info census = {0};
    bool complete = false;
    fold_status st = FOLD_OK;
    switch (op & 7u) {
    case 0:
        st = fold_primary(NULL, &alloc, src, len, &res);
        break;
    case 1:
        st = fold_text(NULL, &alloc, src, len, &res);
        break;
    case 2:
        st = fold_segments(NULL, &alloc, src, len, options, (data[2] & 1u) ? &complete : NULL, &res);
        break;
    case 3:
        st = fold_all(NULL, &alloc, src, len, options, &all);
        break;
    case 4:
        st = fold_census(NULL, &alloc, src, len, &census);
        break;
    case 5:
        st = fold_normalize_nfc(NULL, &alloc, src, len, &res);
        break;
    default:
        st = fold_tokens(NULL, &alloc, src, len, (data[2] & 63u) | ((op & 1u) ? FOLD_TOKEN_SOUND : 0u), options,
                         &tokens);
        break;
    }

    if (st != FOLD_OK) {
        require(res.text == NULL && all.items == NULL && tokens.text == NULL && tokens.items == NULL,
                "out-parameter changed on failure");
        require(st == FOLD_NO_MEMORY || st == FOLD_INVALID_ARGUMENT, "unexpected status");
    } else {
        require(track.calls <= track.fail_at, "allocation failure reported as success");
        if ((op & 7u) <= 1u) {
            check_primary(src, len, &res);
        }
        if ((op & 7u) == 3u) {
            check_primary(src, len, &all.items[0]);
            for (size_t i = 0; i < all.count; i++) {
                check_result(&all.items[i], scalar_count(src, len), true);
            }
        } else if ((op & 7u) > 5u) {
            check_tokens(&tokens, scalar_count(src, len), len);
        } else if ((op & 7u) != 4u) {
            check_result(&res, scalar_count(src, len), (op & 7u) == 0u);
        }
    }
    fold_result_free(&alloc, &res);
    fold_all_free(&alloc, &all);
    fold_tokens_free(&alloc, &tokens);
    require(track.live == 0, "leak");
    free(src);
    return 0;
}
