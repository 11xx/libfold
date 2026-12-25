/* libFuzzer target for fold_tables_from_memory: any blob it accepts must fold text of every script safely. */
#include "fold.h"

#include <stdlib.h>
#include <string.h>

enum {
    PATCH_BYTES = 8,
    MAX_PATCHES = 16,
    HEADER_BYTES = 16,
    DIR_ENTRY_BYTES = 16,
};

static const unsigned char shipped[] = {
#include "fold_tables_full.inc"
};

static const char sample[] = "Café 夜に駆ける 中国银行 音樂觀 一下儿 김연아 ᄒᆞᆫ Привіт Άγγελος สวัสดี ລາວ नमस्ते ខ្មែរ "
                             "محمد שלום ܫܠܡܐ ދިވެހި བོད་ Հայ ①Ａ㎏ゟ 𠮷";

static uint32_t read_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Each 8-byte patch overwrites one word: in a chosen section, or in the header and directory. */
static void apply_patch(unsigned char *blob, const unsigned char *patch) {
    uint32_t sections = read_u32(shipped + 12);
    uint32_t pick = read_u32(patch) >> 8;
    size_t at = 0;
    if (patch[0] >= 200u) {
        at = pick % (HEADER_BYTES + DIR_ENTRY_BYTES * sections);
    } else {
        const unsigned char *dir = shipped + HEADER_BYTES + (size_t)(patch[0] % sections) * DIR_ENTRY_BYTES;
        size_t bytes = (size_t)read_u32(dir + 8) * read_u32(dir + 12);
        if (bytes == 0) {
            return;
        }
        at = read_u32(dir + 4) + ((size_t)pick * 4u) % bytes;
    }
    at &= ~(size_t)3;
    if (at + 4 <= sizeof shipped) {
        memcpy(blob + at, patch + 4, 4);
    }
}

int LLVMFuzzerTestOneInput(const unsigned char *data, size_t size);

int LLVMFuzzerTestOneInput(const unsigned char *data, size_t size) {
    unsigned char *blob = malloc(sizeof shipped);
    void *storage = malloc(fold_tables_storage_size());
    if (blob == NULL || storage == NULL) {
        abort();
    }
    memcpy(blob, shipped, sizeof shipped);
    for (size_t i = 0; i < MAX_PATCHES && (i + 1) * PATCH_BYTES <= size; i++) {
        apply_patch(blob, data + i * PATCH_BYTES);
    }
    const fold_tables *tables = NULL;
    if (fold_tables_from_memory(blob, sizeof shipped, storage, fold_tables_storage_size(), &tables) == FOLD_OK) {
        fold_token_list tokens = {0};
        fold_all_result all = {0};
        if (fold_tokens(tables, NULL, sample, sizeof sample - 1, FOLD_TOKENS_INDEX, NULL, &tokens) == FOLD_OK) {
            fold_tokens_free(NULL, &tokens);
        }
        if (fold_all(tables, NULL, sample, sizeof sample - 1, NULL, &all) == FOLD_OK) {
            fold_all_free(NULL, &all);
        }
    }
    free(storage);
    free(blob);
    return 0;
}
