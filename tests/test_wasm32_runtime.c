/* A program with its own memcpy links against the wasm archive, and the library uses that memcpy. */
#include "fold.h"

static unsigned own_calls;
static unsigned char heap[65536];

void *memcpy(void *dst, const void *src, size_t n);
int consumer_smoke(void);

void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = dst;
    const unsigned char *s = src;
    own_calls++;
    while (n-- > 0) {
        *d++ = *s++;
    }
    return dst;
}

int consumer_smoke(void) {
    static const char expected[] = "cafe";
    fold_arena arena = {0};
    fold_allocator alloc = fold_arena_allocator(&arena, heap, sizeof heap);
    fold_result r = {0};
    if (fold_text(NULL, &alloc, "Caf\xC3\xA9", 5, &r) != FOLD_OK || r.text_len != 4) {
        return 1;
    }
    for (size_t i = 0; i < 4; i++) {
        if (r.text[i] != expected[i]) {
            return 2;
        }
    }
    fold_result_free(&alloc, &r);
    /* Plain ASCII copies the original bytes. A mapped scalar can be encoded directly in its destination. */
    own_calls = 0;
    if (fold_text(NULL, &alloc, expected, 4, &r) != FOLD_OK || r.text_len != 4) {
        return 4;
    }
    fold_result_free(&alloc, &r);
    return own_calls > 0 ? 0 : 3;
}
