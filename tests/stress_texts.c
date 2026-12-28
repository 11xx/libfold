/* Text that no writer meant: invalid encodings, NUL, single letters and marks without end, scripts that change at every
 * letter. Each call must succeed with letters and positions that are in range, in time that grows as the text does. */
#include "stress.h"

#include <time.h>

/* Text of these repeated is or could be a run that some reader scans again, or one with many readings. */
static const char *const patterns[] = {
    "\u0301",
    "a\u0327\u0301",
    "\u0301\u0327",
    "a",
    "a'",
    "é",
    "ü ",
    "Müller ",
    "Đ",
    "\x01",
    "\xFF",
    "\xED\xA0\x80",
    "\xF4\x90\x80\x80",
    "\xE3\x81",
    "\u200D",
    "👩\u200D",
    "中\uFE00",
    "中",
    "樂",
    "長 ",
    "重長 ",
    "音樂",
    "一",
    "人々",
    "々",
    "儿",
    "一下儿",
    "西藏",
    "ー",
    "っ",
    "ゝ",
    "ｶﾞ",
    "か",
    "食べ",
    "三つ",
    "一本",
    "坂本龍一 ",
    "行った",
    "각",
    "한 ",
    "독립문",
    "\u1100",
    "\u1161",
    "\u1112\u119E",
    "\u302E",
    "ก",
    "เ",
    "ๆ",
    "เด็ก",
    "์",
    "ລ",
    "ໆ",
    "ཀ",
    "བཀྲ",
    "་",
    "ྱ",
    "क्",
    "ि",
    "\u09B0",
    "ខ្",
    "ំ",
    "က်",
    "ြ",
    "م",
    "ال",
    "ّ",
    "کتاب",
    "עו",
    "ג'",
    "ְ",
    "ܫ",
    "ދ",
    "щ",
    "ь",
    "'я",
    "Γ",
    "μπ",
    "ա",
    "ու",
    "თ",
    "ﷺ",
    "㍿",
    "①",
    "½",
    "𠮷",
    "中a",
    "aя",
    "中か",
    "ก中",
    "中가",
    "1中",
    "aकก中م",
    "-",
    "/",
    "\n",
};

enum { PATTERNS = sizeof patterns / sizeof patterns[0] };
enum { GROWTH = 8 };

static void every_call(const fold_tables *t, const char *text, size_t len) {
    const fold_convention_set every = fold_conventions_all();
    const fold_options options = {.conventions = &every};
    const uint32_t kinds = FOLD_TOKENS_INDEX | FOLD_TOKEN_SURFACE | FOLD_TOKEN_SILENT | FOLD_TOKEN_SOUND;
    for (size_t k = CALL_PRIMARY; k <= CALL_TOKENS; k++) {
        stress_check(&(stress_call){.kind = (call_kind)k, .kinds = kinds}, t, text, len);
        stress_check(&(stress_call){.kind = (call_kind)k, .kinds = kinds, .options = &options}, t, text, len);
    }
}

/* The copy ends where the text does, so that reading past it is seen. */
static void exact(const fold_tables *t, const char *text, size_t len) {
    char *copy = malloc(len > 0 ? len : 1);
    CHECK(copy != NULL);
    memcpy(copy, text, len);
    every_call(t, copy, len);
    free(copy);
}

static uint32_t next(uint32_t *state) {
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return *state >> 8;
}

void stress_texts(void) {
    enum { NOISE = 1000 };
    const fold_tables *t = stress_load();
    every_call(t, NULL, 0);
    for (size_t i = 0; i < stress_panel_count(); i++) {
        const char *text = stress_panel(i);
        size_t len = strlen(text);
        for (size_t cut = 0; cut < len; cut += 31) {
            exact(t, text, cut);
            exact(t, text + cut, len - cut);
        }
    }
    char noise[NOISE];
    uint32_t state = 1;
    for (size_t round = 0; round < 6; round++) {
        for (size_t i = 0; i < sizeof noise; i++) {
            /* Any byte, bytes that begin or go on with a letter, or NUL between pieces of the panel. */
            uint32_t r = next(&state);
            noise[i] = (char)(round % 3 == 0 ? r : round % 3 == 1 ? 0x80u | (r & 0x7Fu) : 0u);
        }
        for (size_t at = 0; round % 3 == 2 && at + 200 < sizeof noise;) {
            const char *piece = stress_panel(next(&state) % (uint32_t)stress_panel_count());
            size_t len = next(&state) % (uint32_t)strlen(piece);
            memcpy(noise + at, piece, len);
            at += len + 1;
        }
        exact(t, noise, sizeof noise);
    }
    for (size_t i = 0; i < PATTERNS; i++) {
        size_t len = 0;
        char *text = stress_repeat(patterns[i], strlen(patterns[i]), 300, false, &len);
        exact(t, text, len);
        free(text);
    }
    stress_unload(t);
    printf("stress: hostile texts folded\n");
}

static double seconds_for(const stress_call *call, const char *text, size_t len) {
    clock_t start = clock();
    stress_check(call, NULL, text, len);
    return (double)(clock() - start) / CLOCKS_PER_SEC;
}

/* Compares a text with one eight times as long. Work that grows with the square of the length takes 64 times as long.
 * The clock is coarse and other programs disturb it, so a slow pair is timed again before it counts. */
void stress_growth(size_t small) {
    const fold_convention_set every = fold_conventions_all();
    const fold_options options = {.conventions = &every};
    const stress_call calls[] = {
        {.kind = CALL_PRIMARY},
        {.kind = CALL_NFC},
        {.kind = CALL_ALL, .options = &options},
        {.kind = CALL_TOKENS, .kinds = FOLD_TOKENS_INDEX | FOLD_TOKEN_SURFACE | FOLD_TOKEN_SOUND, .options = &options},
    };
    for (size_t i = 0; i < PATTERNS; i++) {
        size_t short_len = 0;
        size_t long_len = 0;
        char *brief = stress_repeat(patterns[i], strlen(patterns[i]), small, false, &short_len);
        char *full = stress_repeat(patterns[i], strlen(patterns[i]), small * GROWTH, false, &long_len);
        for (size_t c = 0; c < sizeof calls / sizeof calls[0]; c++) {
            bool linear = false;
            for (int attempt = 0; attempt < 4 && !linear; attempt++) {
                double base = seconds_for(&calls[c], brief, short_len);
                linear = seconds_for(&calls[c], full, long_len) < base * (double)(GROWTH * 3) + 0.02;
            }
            CHECK_MSG(linear, patterns[i]);
        }
        free(full);
        free(brief);
    }
    printf("stress: time grows with the length for %d texts\n", (int)PATTERNS);
}
