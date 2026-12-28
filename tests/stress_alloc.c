/* Fail each allocation of each call in turn. Every failure must be reported as FOLD_NO_MEMORY, leave the output alone
 * and give all storage back, with the size and alignment that it was asked for with. */
#include "stress.h"

#include "fold_internal.h"

typedef struct ledger {
    size_t live;
    size_t calls;
    size_t fail_at;
    bool asked; /* The call that was to fail was made. */
} ledger;

typedef struct block {
    _Alignas(max_align_t) size_t size;
    size_t align;
} block;

static bool refuses(ledger *l) {
    bool now = l->calls++ == l->fail_at;
    l->asked = l->asked || now;
    return now;
}

static void *ledger_alloc(void *user, size_t size, size_t align) {
    ledger *l = user;
    CHECK(size > 0 && align > 0 && (align & (align - 1)) == 0 && align <= _Alignof(max_align_t));
    if (refuses(l)) {
        return NULL;
    }
    block *b = malloc(sizeof *b + size);
    CHECK(b != NULL);
    *b = (block){.size = size, .align = align};
    memset(b + 1, 0xA5, size);
    l->live++;
    return b + 1;
}

static void ledger_free(void *user, void *ptr, size_t old_size, size_t align) {
    ledger *l = user;
    CHECK(ptr != NULL && l->live > 0);
    block *b = (block *)ptr - 1;
    CHECK(b->size == old_size && b->align == align);
    l->live--;
    free(b);
}

/* Always moves, so that a pointer into the old block does not go unseen. */
static void *ledger_realloc(void *user, void *ptr, size_t old_size, size_t new_size, size_t align) {
    CHECK(ptr != NULL || old_size == 0);
    CHECK(new_size > 0);
    void *next = ledger_alloc(user, new_size, align);
    if (next != NULL && ptr != NULL) {
        memcpy(next, ptr, old_size < new_size ? old_size : new_size);
        ledger_free(user, ptr, old_size, align);
    }
    return next;
}

typedef union any_output {
    fold_result one;
    fold_all_result all;
    fold_token_list tokens;
    fold_census_info census;
} any_output;

static bool same_bytes(const void *a, int byte, size_t size) {
    const unsigned char *p = a;
    size_t i = 0;
    while (i < size && p[i] == (unsigned char)byte) {
        i++;
    }
    return i == size;
}

static fold_status run(const stress_call *call, const fold_tables *t, const fold_allocator *alloc, const char *text,
                       size_t len, any_output *out) {
    switch (call->kind) {
    case CALL_PRIMARY:
        return fold_primary(t, alloc, text, len, &out->one);
    case CALL_TEXT:
        return fold_text(t, alloc, text, len, &out->one);
    case CALL_NFC:
        return fold_normalize_nfc(t, alloc, text, len, &out->one);
    case CALL_SEGMENTS:
        return fold_segments(t, alloc, text, len, call->options, NULL, &out->one);
    case CALL_ALL:
        return fold_all(t, alloc, text, len, call->options, &out->all);
    case CALL_CENSUS:
        return fold_census(t, alloc, text, len, &out->census);
    case CALL_TOKENS:
        break;
    }
    return fold_tokens(t, alloc, text, len, call->kinds, call->options, &out->tokens);
}

static void release(const stress_call *call, const fold_allocator *alloc, any_output *out) {
    if (call->kind == CALL_ALL) {
        fold_all_free(alloc, &out->all);
    } else if (call->kind == CALL_TOKENS) {
        fold_tokens_free(alloc, &out->tokens);
    } else if (call->kind != CALL_CENSUS) {
        fold_result_free(alloc, &out->one);
    }
}

static void check_letters(const char *text, size_t len, const uint32_t *index, size_t index_len, size_t scalars) {
    size_t count = 0;
    for (size_t pos = 0; pos < len; count++) {
        uint32_t cp = 0;
        size_t size = fold_internal_decode_utf8(text, len, pos, &cp);
        CHECK(cp != 0xFFFDu || (size == 3 && memcmp(text + pos, "\xEF\xBF\xBD", 3) == 0));
        pos += size;
    }
    CHECK(text[len] == '\0');
    CHECK(index == NULL || index_len == count);
    for (size_t i = 0; index != NULL && i < index_len; i++) {
        CHECK(index[i] < scalars);
    }
}

void stress_check(const stress_call *call, const fold_tables *t, const char *text, size_t len) {
    any_output out = {0};
    CHECK(run(call, t, NULL, text, len, &out) == FOLD_OK);
    size_t scalars = 0;
    for (size_t pos = 0; pos < len; scalars++) {
        uint32_t cp = 0;
        pos += fold_internal_decode_utf8(text, len, pos, &cp);
    }
    if (call->kind == CALL_TOKENS) {
        for (size_t i = 0; i < out.tokens.count; i++) {
            const fold_token *token = &out.tokens.items[i];
            CHECK(token->from < token->to && token->begin < token->end && token->end <= scalars);
            CHECK(token->byte_begin < token->byte_end && token->byte_end <= len);
            CHECK((size_t)token->text + token->text_len <= out.tokens.text_len);
        }
    } else if (call->kind == CALL_ALL) {
        CHECK(out.all.count > 0);
        for (size_t i = 0; i < out.all.count; i++) {
            const fold_result *r = &out.all.items[i];
            check_letters(r->text, r->text_len, r->src_index, r->src_index_len, scalars);
        }
    } else if (call->kind != CALL_CENSUS) {
        check_letters(out.one.text, out.one.text_len, out.one.src_index, out.one.src_index_len, scalars);
    }
    release(call, NULL, &out);
}

/* Fails each allocation of a call that makes at most this many, and of a longer one the same number spread over it. */
size_t stress_allocations(const stress_call *call, const fold_tables *t, const char *text, size_t len, bool can_realloc,
                          size_t most) {
    ledger l = {.fail_at = SIZE_MAX};
    fold_allocator alloc = {.alloc = ledger_alloc, .free = ledger_free, .user = &l};
    alloc.realloc = can_realloc ? ledger_realloc : NULL;
    any_output out;
    CHECK(run(call, t, &alloc, text, len, &out) == FOLD_OK);
    release(call, &alloc, &out);
    CHECK_MSG(l.live == 0, text);
    size_t calls = l.calls;
    size_t step = calls / most + 1;
    for (size_t n = 0; n < calls; n += step) {
        l = (ledger){.fail_at = n};
        memset(&out, 0x5A, sizeof out);
        fold_status st = run(call, t, &alloc, text, len, &out);
        CHECK_MSG(l.asked, text);
        CHECK_MSG(st == FOLD_NO_MEMORY, text);
        CHECK_MSG(same_bytes(&out, 0x5A, sizeof out), text);
        CHECK_MSG(l.live == 0, text);
    }
    return calls;
}
