#include "fold.h"
#include "fold_internal.h"

#include <inttypes.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef FOLD_CASES_PATH
#define FOLD_CASES_PATH "tests/fold_cases.tsv"
#endif

#ifndef NFC_CASES_PATH
#error "NFC_CASES_PATH must name NormalizationTest.txt of the vendored Unicode version"
#endif

#ifdef FOLD_USE_CORE_TABLES
#define FOLD_TABLE_INC_PATH "src/fold_tables_core.inc"
#else
#define FOLD_TABLE_INC_PATH "src/fold_tables_full.inc"
#endif

static void fail_at(int line, const char *expr, const char *detail) {
    if (detail != NULL) {
        fprintf(stderr, "FAIL test_fold.c:%d: %s (%s)\n", line, expr, detail);
    } else {
        fprintf(stderr, "FAIL test_fold.c:%d: %s\n", line, expr);
    }
    exit(1);
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fail_at(__LINE__, #cond, NULL);                                                                            \
        }                                                                                                              \
    } while (0)

#define CHECK_MSG(cond, msg)                                                                                           \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fail_at(__LINE__, #cond, (msg));                                                                           \
        }                                                                                                              \
    } while (0)

static size_t utf8_scalar_count(const char *s, size_t len) {
    size_t count = 0;
    for (size_t i = 0; i < len; i++) {
        if (((unsigned char)s[i] & 0xC0u) != 0x80u) {
            count++;
        }
    }
    return count;
}

static bool has_token(const char *tokens, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    size_t pos = 0;
    while (pos < len) {
        while (pos < len && tokens[pos] == ' ') {
            pos++;
        }
        size_t start = pos;
        while (pos < len && tokens[pos] != ' ') {
            pos++;
        }
        if (pos - start == nlen && memcmp(tokens + start, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

static bool all_contains(const fold_all_result *all, const char *expected) {
    size_t elen = strlen(expected);
    for (size_t i = 0; i < all->count; i++) {
        if (all->items[i].text_len == elen && memcmp(all->items[i].text, expected, elen) == 0) {
            return true;
        }
    }
    return false;
}

static const fold_result *all_find(const fold_all_result *all, const char *expected) {
    size_t elen = strlen(expected);
    for (size_t i = 0; i < all->count; i++) {
        if (all->items[i].text_len == elen && memcmp(all->items[i].text, expected, elen) == 0) {
            return &all->items[i];
        }
    }
    return NULL;
}

static void check_src_index_eq(const fold_result *res, const uint32_t *expected, size_t count, int line) {
    if (res->src_index_len != count) {
        fprintf(stderr, "FAIL test_fold.c:%d: src_index_len=%zu expected=%zu\n", line, res->src_index_len, count);
        exit(1);
    }
    for (size_t i = 0; i < count; i++) {
        if (res->src_index[i] != expected[i]) {
            fprintf(stderr, "FAIL test_fold.c:%d: src_index[%zu]=%" PRIu32 " expected=%" PRIu32 "\n", line, i,
                    res->src_index[i], expected[i]);
            exit(1);
        }
    }
}

static void check_text_eq(const char *input, const char *expected, int line) {
    fold_result res = {0};
    fold_status st = fold_text(NULL, NULL, input, strlen(input), &res);
    if (st != FOLD_OK) {
        fprintf(stderr, "FAIL test_fold.c:%d: fold_text failed (%d) for '%s'\n", line, (int)st, input);
        exit(1);
    }
    size_t elen = strlen(expected);
    if (res.text_len != elen || memcmp(res.text, expected, elen) != 0) {
        fprintf(stderr, "FAIL test_fold.c:%d: fold_text('%s')='%s' expected='%s'\n", line, input, res.text, expected);
        exit(1);
    }
    fold_result_free(NULL, &res);
}

static void check_segments_eq(const char *a, const char *b, int line) {
    fold_result ra = {0};
    fold_result rb = {0};
    if (fold_segments(NULL, NULL, a, strlen(a), NULL, &ra) != FOLD_OK ||
        fold_segments(NULL, NULL, b, strlen(b), NULL, &rb) != FOLD_OK) {
        fail_at(line, "fold_segments", "call failed");
    }
    if (ra.text_len != rb.text_len || memcmp(ra.text, rb.text, ra.text_len) != 0) {
        fprintf(stderr, "FAIL test_fold.c:%d: segments mismatch '%s' vs '%s'\n", line, ra.text, rb.text);
        exit(1);
    }
    fold_result_free(NULL, &ra);
    fold_result_free(NULL, &rb);
}

static char *read_entire_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    CHECK_MSG(fp != NULL, path);
    CHECK(fseek(fp, 0, SEEK_END) == 0);
    long sz = ftell(fp);
    CHECK(sz >= 0);
    CHECK(fseek(fp, 0, SEEK_SET) == 0);
    size_t len = (size_t)sz;
    char *buf = malloc(len + 1u);
    CHECK(buf != NULL);
    if (len > 0) {
        CHECK(fread(buf, 1, len, fp) == len);
    }
    buf[len] = '\0';
    fclose(fp);
    *out_len = len;
    return buf;
}

static void check_corpus_row(const char *line, size_t line_len) {
    const char *fields[256];
    size_t field_lens[256];
    size_t nfields = 0;
    size_t pos = 0;
    while (pos <= line_len && nfields < 256u) {
        size_t start = pos;
        while (pos < line_len && line[pos] != '\t') {
            pos++;
        }
        fields[nfields] = line + start;
        field_lens[nfields] = pos - start;
        nfields++;
        if (pos == line_len) {
            break;
        }
        pos++;
    }
    CHECK_MSG(nfields >= 2u, "corpus row needs at least 2 tab-separated fields");

    const char *input = fields[0];
    size_t input_len = field_lens[0];
    fold_result txt = {0};
    CHECK(fold_text(NULL, NULL, input, input_len, &txt) == FOLD_OK);
    if (txt.text_len != field_lens[1] || memcmp(txt.text, fields[1], field_lens[1]) != 0) {
        fprintf(stderr, "FAIL corpus primary: input='%.*s' got='%.*s' expected='%.*s'\n", (int)input_len, input,
                (int)txt.text_len, txt.text, (int)field_lens[1], fields[1]);
        exit(1);
    }
    fold_result_free(NULL, &txt);

    fold_result pri = {0};
    CHECK(fold_primary(NULL, NULL, input, input_len, &pri) == FOLD_OK);
    CHECK(pri.text_len == field_lens[1] && memcmp(pri.text, fields[1], field_lens[1]) == 0);
    size_t input_scalars = utf8_scalar_count(input, input_len);
    CHECK(pri.src_index_len == utf8_scalar_count(pri.text, pri.text_len));
    for (size_t i = 0; i < pri.src_index_len; i++) {
        CHECK(pri.src_index[i] < input_scalars);
    }
    fold_result_free(NULL, &pri);

    if (nfields <= 2u) {
        return;
    }

    fold_all_result all = {0};
    CHECK(fold_all(NULL, NULL, input, input_len, NULL, &all) == FOLD_OK);
    if (all.count != nfields - 1u) {
        fprintf(stderr, "FAIL corpus segments count: input='%.*s' got=%zu expected=%zu\n", (int)input_len, input,
                all.count, nfields - 1u);
        exit(1);
    }
    size_t expected_seg_bytes = 0;
    for (size_t i = 0; i < all.count; i++) {
        if (all.items[i].text_len != field_lens[i + 1u] ||
            memcmp(all.items[i].text, fields[i + 1u], field_lens[i + 1u]) != 0) {
            fprintf(stderr, "FAIL corpus segment[%zu]: input='%.*s' got='%.*s' expected='%.*s'\n", i, (int)input_len,
                    input, (int)all.items[i].text_len, all.items[i].text, (int)field_lens[i + 1u], fields[i + 1u]);
            exit(1);
        }
        CHECK(all.items[i].src_index_len == utf8_scalar_count(all.items[i].text, all.items[i].text_len));
        for (size_t j = 0; j < all.items[i].src_index_len; j++) {
            CHECK(all.items[i].src_index[j] < input_scalars);
        }
        expected_seg_bytes += field_lens[i + 1u] + (i > 0u ? 1u : 0u);
    }
    fold_all_free(NULL, &all);

    fold_result segs = {0};
    CHECK(fold_segments(NULL, NULL, input, input_len, NULL, &segs) == FOLD_OK);
    CHECK(segs.text_len == expected_seg_bytes);
    size_t off = 0;
    for (size_t i = 1u; i < nfields; i++) {
        if (i > 1u) {
            CHECK(segs.text[off] == FOLD_SEGMENT_SEPARATOR);
            off++;
        }
        CHECK(memcmp(segs.text + off, fields[i], field_lens[i]) == 0);
        off += field_lens[i];
    }
    fold_result_free(NULL, &segs);
}

static void test_golden_corpus(void) {
    size_t len = 0;
    char *data = read_entire_file(FOLD_CASES_PATH, &len);
    size_t rows = 0;
    size_t pos = 0;
    while (pos < len) {
        size_t start = pos;
        while (pos < len && data[pos] != '\n') {
            pos++;
        }
        size_t line_len = pos - start;
        if (pos < len && data[pos] == '\n') {
            pos++;
        }
        if (line_len > 0 && data[start + line_len - 1u] == '\r') {
            line_len--;
        }
        size_t trim = 0;
        while (trim < line_len && (data[start + trim] == ' ' || data[start + trim] == '\t')) {
            trim++;
        }
        if (trim == line_len || data[start + trim] == '#') {
            continue;
        }
        check_corpus_row(data + start, line_len);
        rows++;
    }
    free(data);
    CHECK(rows > 150u);
}

static void test_src_index_basic(void) {
    fold_result r = {0};

    CHECK(fold_primary(NULL, NULL, "Hello", 5u, &r) == FOLD_OK);
    CHECK(strcmp(r.text, "hello") == 0);
    const uint32_t exp_hello[] = {0, 1, 2, 3, 4};
    check_src_index_eq(&r, exp_hello, 5u, __LINE__);
    fold_result_free(NULL, &r);

    const char *cafe = "caf\xC3\xA9";
    CHECK(fold_primary(NULL, NULL, cafe, strlen(cafe), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "cafe") == 0);
    const uint32_t exp_cafe[] = {0, 1, 2, 3};
    check_src_index_eq(&r, exp_cafe, 4u, __LINE__);
    fold_result_free(NULL, &r);

    const char *nfd_e = "e\xCC\x81";
    CHECK(fold_primary(NULL, NULL, nfd_e, strlen(nfd_e), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "e") == 0);
    const uint32_t exp_e[] = {0};
    check_src_index_eq(&r, exp_e, 1u, __LINE__);
    fold_result_free(NULL, &r);

    const char *kelvin = "Cafe\xCC\x81\xE2\x84\xAA";
    CHECK(fold_primary(NULL, NULL, kelvin, strlen(kelvin), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "cafek") == 0);
    const uint32_t exp_kelvin[] = {0, 1, 2, 3, 5};
    check_src_index_eq(&r, exp_kelvin, 5u, __LINE__);
    fold_result_free(NULL, &r);

    const char *sharp = "a\xC3\x9F"
                        "b";
    CHECK(fold_primary(NULL, NULL, sharp, strlen(sharp), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "assb") == 0);
    const uint32_t exp_sharp[] = {0, 1, 1, 2};
    check_src_index_eq(&r, exp_sharp, 4u, __LINE__);
    fold_result_free(NULL, &r);

    const char *greek = "\xCE\x98\xCE\xB5\xCF\x8C\xCF\x82";
    CHECK(fold_primary(NULL, NULL, greek, strlen(greek), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "theos") == 0);
    const uint32_t exp_greek[] = {0, 0, 1, 2, 3};
    check_src_index_eq(&r, exp_greek, 5u, __LINE__);
    fold_result_free(NULL, &r);
}

static void test_src_index_scripts_and_astral(void) {
    fold_result r = {0};

    const char *hangul = "a\xEC\x95\x85\xEB\x8B\xA8";
    CHECK(fold_primary(NULL, NULL, hangul, strlen(hangul), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "aakdan") == 0);
    const uint32_t exp_hangul[] = {0, 1, 1, 2, 2, 2};
    check_src_index_eq(&r, exp_hangul, 6u, __LINE__);
    fold_result_free(NULL, &r);

    const char *kana = "\xE3\x81\x95\xE3\x82\x93";
    CHECK(fold_primary(NULL, NULL, kana, strlen(kana), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "san") == 0);
    const uint32_t exp_kana[] = {0, 0, 1};
    check_src_index_eq(&r, exp_kana, 3u, __LINE__);
    fold_result_free(NULL, &r);

    const char *compat = "A\xEF\xBD\xB6\xEF\xBE\x9E"
                         "B\xEF\xBE\x8A\xEF\xBE\x9F"
                         "C";
    CHECK(fold_primary(NULL, NULL, compat, strlen(compat), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "agabpac") == 0);
    const uint32_t exp_compat[] = {0, 1, 1, 3, 4, 4, 6};
    check_src_index_eq(&r, exp_compat, 7u, __LINE__);
    fold_result_free(NULL, &r);

    const char *square = "x\xE3\x8C\x94";
    CHECK(fold_primary(NULL, NULL, square, strlen(square), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "xkiro") == 0);
    const uint32_t exp_square[] = {0, 1, 1, 1, 1};
    check_src_index_eq(&r, exp_square, 5u, __LINE__);
    fold_result_free(NULL, &r);

    const char *astral_cjk = "a\xF0\xA0\x80\x8B"
                             "b";
    CHECK(fold_primary(NULL, NULL, astral_cjk, strlen(astral_cjk), &r) == FOLD_OK);
    CHECK(utf8_scalar_count(r.text, r.text_len) == 3u);
    const uint32_t exp_astral[] = {0, 1, 2};
    check_src_index_eq(&r, exp_astral, 3u, __LINE__);
    fold_result_free(NULL, &r);

    const char *emoji = "a\xF0\x9F\x8E\xB5"
                        "b";
    CHECK(fold_primary(NULL, NULL, emoji, strlen(emoji), &r) == FOLD_OK);
    CHECK(utf8_scalar_count(r.text, r.text_len) == 3u);
    check_src_index_eq(&r, exp_astral, 3u, __LINE__);
    fold_result_free(NULL, &r);

    const char *dropped = "a\xE2\x80\x8E"
                          "b\xE2\x81\xA0"
                          "c\x1F"
                          "d\te";
    CHECK(fold_primary(NULL, NULL, dropped, strlen(dropped), &r) == FOLD_OK);
    CHECK(strcmp(r.text, "abcd\te") == 0);
    const uint32_t exp_dropped[] = {0, 2, 4, 6, 7, 8};
    check_src_index_eq(&r, exp_dropped, 6u, __LINE__);
    fold_result_free(NULL, &r);
}

static void test_src_index_alternates(void) {
    fold_all_result all = {0};

    const char *tokyo = "\xE6\x9D\xB1\xE4\xBA\xAC";
    CHECK(fold_all(NULL, NULL, tokyo, strlen(tokyo), NULL, &all) == FOLD_OK);
    const fold_result *hepburn = all_find(&all, "tokyo");
    CHECK(hepburn != NULL);
    const uint32_t exp_tokyo[] = {0, 0, 1, 1, 1};
    check_src_index_eq(hepburn, exp_tokyo, 5u, __LINE__);
    fold_all_free(NULL, &all);

    const char *music_view = "\xE9\x9F\xB3\xE6\xA8\x82\xE8\xA7\x80";
    CHECK(fold_all(NULL, NULL, music_view, strlen(music_view), NULL, &all) == FOLD_OK);
    const fold_result *yyg = all_find(&all, "yinyueguan");
    CHECK(yyg != NULL);
    const uint32_t exp_yyg[] = {0, 0, 0, 1, 1, 1, 2, 2, 2, 2};
    check_src_index_eq(yyg, exp_yyg, 10u, __LINE__);
    fold_all_free(NULL, &all);

    const char *namgung = "\xEB\x82\xA8\xEA\xB6\x81\xEB\xAF\xBC";
    CHECK(fold_all(NULL, NULL, namgung, strlen(namgung), NULL, &all) == FOLD_OK);
    const fold_result *ngm = all_find(&all, "namgoongmin");
    CHECK(ngm != NULL);
    const uint32_t exp_ngm[] = {0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2};
    check_src_index_eq(ngm, exp_ngm, 11u, __LINE__);
    fold_all_free(NULL, &all);

    const char *iter = "\xE3\x81\xA4\xE3\x82\x9E";
    CHECK(fold_all(NULL, NULL, iter, strlen(iter), NULL, &all) == FOLD_OK);
    const fold_result *tsuzu = all_find(&all, "tsuzu");
    CHECK(tsuzu != NULL);
    const uint32_t exp_tsuzu[] = {0, 0, 0, 1, 1};
    check_src_index_eq(tsuzu, exp_tsuzu, 5u, __LINE__);
    fold_all_free(NULL, &all);
}

static void test_nfc_invariants(void) {
    fold_result nfc = {0};

    const char *nfd_cafe = "cafe\xCC\x81";
    const char *nfc_cafe = "caf\xC3\xA9";
    CHECK(fold_normalize_nfc(NULL, NULL, nfd_cafe, strlen(nfd_cafe), &nfc) == FOLD_OK);
    CHECK(strcmp(nfc.text, nfc_cafe) == 0);
    fold_result_free(NULL, &nfc);
    check_segments_eq(nfd_cafe, nfc_cafe, __LINE__);

    check_segments_eq("Mu\xCC\x88ller", "M\xC3\xBCller", __LINE__);
    check_segments_eq("\xE3\x83\x86\xE3\x82\x99\xE3\x82\xB9\xE3\x82\xB3", "\xE3\x83\x87\xE3\x82\xB9\xE3\x82\xB3",
                      __LINE__);
    check_segments_eq("\xE3\x83\x8F\xE3\x82\x9A", "\xE3\x83\x91", __LINE__);

    /* Hangul jamo NFD vs precomposed NFC. */
    const char *jamo = "\xE1\x84\x92\xE1\x85\xA1\xE1\x86\xAB\xE1\x84\x80\xE1\x85\xAE\xE1\x86\xA8";
    const char *hangul = "\xED\x95\x9C\xEA\xB5\xAD";
    CHECK(fold_normalize_nfc(NULL, NULL, jamo, strlen(jamo), &nfc) == FOLD_OK);
    CHECK(strcmp(nfc.text, hangul) == 0);
    fold_result_free(NULL, &nfc);
    check_segments_eq(jamo, hangul, __LINE__);

    fold_result jr = {0};
    CHECK(fold_primary(NULL, NULL, jamo, strlen(jamo), &jr) == FOLD_OK);
    CHECK(strcmp(jr.text, "hanguk") == 0);
    const uint32_t exp_jamo[] = {0, 0, 0, 3, 3, 3};
    check_src_index_eq(&jr, exp_jamo, 6u, __LINE__);
    fold_result_free(NULL, &jr);

    /* A starter that could compose, but has no partner before it, keeps its own source position. */
    static const struct {
        const char *text;
        const char *primary;
        uint32_t index[2];
    } lone[] = {
        {"x\xE1\x85\xA1\xCD\x80", "xa", {0, 1}},
        {"x\xE1\x85\xA1\xCC\x80", "xa", {0, 1}},
    };
    for (size_t i = 0; i < sizeof lone / sizeof lone[0]; i++) {
        CHECK(fold_primary(NULL, NULL, lone[i].text, strlen(lone[i].text), &jr) == FOLD_OK);
        CHECK_MSG(strcmp(jr.text, lone[i].primary) == 0, jr.text);
        check_src_index_eq(&jr, lone[i].index, 2u, __LINE__);
        fold_result_free(NULL, &jr);
    }

    /* Out-of-order Tibetan combining marks and Greek excluded U+0344. */
    check_segments_eq("\xE0\xBD\xA6\xE0\xBD\xB2\xE0\xBD\xB1", "\xE0\xBD\xA6\xE0\xBD\xB1\xE0\xBD\xB2", __LINE__);
    check_segments_eq("\xE0\xBD\xB2\xE0\xBD\xB1", "\xE0\xBD\xB1\xE0\xBD\xB2", __LINE__);
    check_segments_eq("\xCE\xB1\xCE\xB9\xCD\x84", "\xCE\xB1\xCE\x90", __LINE__);
    check_segments_eq("\xE0\xB2\x95\xE0\xB3\x86\xE0\xB3\x82\xE0\xB3\x95", "\xE0\xB2\x95\xE0\xB3\x8B", __LINE__);

    /* Excluded composition U+0958 decomposes and stays decomposed in NFC. */
    const char *qa = "\xE0\xA5\x98";
    const char *qa_nfd = "\xE0\xA4\x95\xE0\xA4\xBC";
    CHECK(fold_normalize_nfc(NULL, NULL, qa, strlen(qa), &nfc) == FOLD_OK);
    CHECK(strcmp(nfc.text, qa_nfd) == 0);
    fold_result nfc2 = {0};
    CHECK(fold_normalize_nfc(NULL, NULL, nfc.text, nfc.text_len, &nfc2) == FOLD_OK);
    CHECK(strcmp(nfc2.text, nfc.text) == 0);
    fold_result_free(NULL, &nfc2);
    fold_result_free(NULL, &nfc);
}

static void test_astral_han(void) {
    uint32_t flags = fold_tables_profile_flags(NULL);

    /* Astral Han passthrough works in every profile. */
    const char *ext_b = "\xF0\xA0\x80\x8B";
    check_text_eq(ext_b, ext_b, __LINE__);

    if ((flags & FOLD_PROFILE_FULL) == 0u) {
        return;
    }

    /* Astral simplification pairs and BMP-to-astral simplification. */
    check_text_eq("\xF0\xA1\x91\x8D", "\xF0\xAB\xAD\xBC", __LINE__);
    check_text_eq("\xF0\xA8\xA7\x80", "\xF0\xAC\xAD\x8A", __LINE__);
    check_text_eq("\xE8\xA8\x8F", "\xF0\xAC\xA3\x99", __LINE__);

    /* Multi-step simplification chains are terminal and idempotent. */
    check_text_eq("\xE9\x89\x85", "\xE5\xB7\xA8", __LINE__);
    check_text_eq("\xE9\x92\x9C", "\xE5\xB7\xA8", __LINE__);
    check_text_eq("\xE6\xAC\x93", "\xE6\xA1\xA3", __LINE__);
    check_text_eq("\xF0\xA3\x97\x8B", "\xE6\xA1\xA3", __LINE__);
    check_text_eq("\xE6\xAA\x94", "\xE6\xA1\xA3", __LINE__);

    /* Astral pinyin lookup and word composition next to an astral ideograph. */
    fold_all_result all = {0};
    const char *astral_word = "\xF0\xA0\xB2\x8E\xE9\x9F\xB3\xE4\xB9\x90";
    CHECK(fold_all(NULL, NULL, astral_word, strlen(astral_word), NULL, &all) == FOLD_OK);
    CHECK(all_contains(&all, "feiyinyue"));
    CHECK(all_contains(&all, "fayinyue"));
    CHECK(all_contains(&all, "wayinyue"));
    fold_all_free(NULL, &all);
}

static void test_census_and_polyphones(void) {
    fold_census_info info = {0};

    CHECK(fold_census(NULL, NULL, "hello", 5u, &info) == FOLD_OK);
    CHECK(info.positions == 0u && info.product == 1u && info.variants == 1u && !info.capped);
    CHECK(info.alternate_scalars == 0u);

    const char *three = "\xE9\x83\xBD\xE9\x83\xBD\xE9\x83\xBD";
    CHECK(fold_census(NULL, NULL, three, strlen(three), &info) == FOLD_OK);
    CHECK(info.positions == 3u && info.product == 8u && info.variants == 8u && !info.capped);
    CHECK(info.alternate_scalars > 0u);

    const char *four_zha = "\xE8\xBD\xA7\xE8\xBD\xA7\xE8\xBD\xA7\xE8\xBD\xA7";
    CHECK(fold_census(NULL, NULL, four_zha, strlen(four_zha), &info) == FOLD_OK);
    CHECK(info.product == 81u && info.variants == 64u && info.capped);

    fold_all_result all = {0};
    CHECK(fold_all(NULL, NULL, four_zha, strlen(four_zha), NULL, &all) == FOLD_OK);
    CHECK(all.count == 65u);
    CHECK(strcmp(all.items[1].text, "yayayaya") == 0);
    CHECK(strcmp(all.items[2].text, "zhazhazhazha") == 0);
    CHECK(strcmp(all.items[3].text, "gagagaga") == 0);
    CHECK(all_contains(&all, "zhayayaya"));
    CHECK(all_contains(&all, "yayayaga"));
    fold_all_free(NULL, &all);

    const char *four_zha_du = "\xE8\xBD\xA7\xE8\xBD\xA7\xE8\xBD\xA7\xE8\xBD\xA7\xE9\x83\xBD";
    CHECK(fold_all(NULL, NULL, four_zha_du, strlen(four_zha_du), NULL, &all) == FOLD_OK);
    CHECK(all_contains(&all, "gagagagadou"));
    fold_all_free(NULL, &all);

    const char *multi_run = "\xE9\x83\xBD\xE9\x83\xBD\xE9\x83\xBD \xE9\x83\xBD\xE9\x83\xBD \xE9\x83\xBD\xE9\x83\xBD";
    CHECK(fold_census(NULL, NULL, multi_run, strlen(multi_run), &info) == FOLD_OK);
    CHECK(info.product == 128u && info.variants == 8u && info.capped);

    const char *tied_trad = "\xE9\x9F\xB3\xE6\xA8\x82\xE8\xA7\x80";
    const char *tied_simp = "\xE9\x9F\xB3\xE4\xB9\x90\xE8\xA7\x82";
    CHECK(fold_census(NULL, NULL, tied_trad, strlen(tied_trad), &info) == FOLD_OK);
    CHECK(info.product == 2u && info.variants == 2u && !info.capped);
    check_segments_eq(tied_trad, tied_simp, __LINE__);

    const char *mixed =
        "\xE7\xA8\xB2\xE5\x9E\xA3\xE8\xB2\xB4\xE7\xB9\x81/\xE8\xAA\xB0\xE3\x81\x9D\xE3\x81\xAE\xE5\xA4\xA2";
    CHECK(fold_all(NULL, NULL, mixed, strlen(mixed), NULL, &all) == FOLD_OK);
    CHECK(all_contains(&all, "daoyuanguifan/sheisonomeng"));
    CHECK(all_contains(&all, "daoyuanguifan/shuisonomeng"));
    CHECK(all_contains(&all, "daoyuanguipo/shuisonomeng"));
    fold_all_free(NULL, &all);
}

static unsigned char *load_mzft_bytes_from_inc(const char *path, size_t *out_size) {
    size_t text_len = 0;
    char *text = read_entire_file(path, &text_len);
    const char *p = strchr(text, '{');
    p = (p != NULL) ? (p + 1) : text;

    size_t cap = 65536u;
    size_t len = 0;
    unsigned char *bytes = malloc(cap);
    CHECK(bytes != NULL);

    while (*p != '\0' && *p != '}') {
        if (p[0] == '/' && p[1] == '/') {
            while (*p != '\0' && *p != '\n') {
                p++;
            }
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p != '\0' && !(p[0] == '*' && p[1] == '/')) {
                p++;
            }
            if (*p != '\0') {
                p += 2;
            }
            continue;
        }
        if (*p >= '0' && *p <= '9') {
            char *end = NULL;
            unsigned long v = strtoul(p, &end, 0);
            CHECK(end != p && v <= 0xFFul);
            if (len == cap) {
                cap *= 2u;
                unsigned char *grown = realloc(bytes, cap);
                CHECK(grown != NULL);
                bytes = grown;
            }
            bytes[len++] = (unsigned char)v;
            p = end;
            continue;
        }
        p++;
    }

    free(text);
    CHECK(len >= 16u);
    *out_size = len;
    return bytes;
}

static void check_tables_match_default(const fold_tables *mem_t) {
    CHECK(fold_cache_signature(mem_t, NULL) == fold_cache_signature(NULL, NULL));
    CHECK(fold_tables_profile_flags(mem_t) == fold_tables_profile_flags(NULL));

    const char *samples[] = {
        "Caf\xC3\xA9 \xC3\x9F",
        "\xE6\x9D\xB1\xE4\xBA\xAC\xE3\x81\xAE\xE5\xA4\x9C",
        "\xE9\x9F\xB3\xE6\xA8\x82\xE8\xA7\x80",
        "e\xCC\x81",
    };
    for (size_t i = 0; i < sizeof samples / sizeof samples[0]; i++) {
        size_t slen = strlen(samples[i]);
        fold_result a = {0};
        fold_result b = {0};

        CHECK(fold_text(NULL, NULL, samples[i], slen, &a) == FOLD_OK);
        CHECK(fold_text(mem_t, NULL, samples[i], slen, &b) == FOLD_OK);
        CHECK(a.text_len == b.text_len && memcmp(a.text, b.text, a.text_len) == 0);
        fold_result_free(NULL, &a);
        fold_result_free(NULL, &b);

        CHECK(fold_primary(NULL, NULL, samples[i], slen, &a) == FOLD_OK);
        CHECK(fold_primary(mem_t, NULL, samples[i], slen, &b) == FOLD_OK);
        CHECK(a.text_len == b.text_len && memcmp(a.text, b.text, a.text_len) == 0);
        CHECK(a.src_index_len == b.src_index_len);
        if (a.src_index_len > 0u) {
            CHECK(memcmp(a.src_index, b.src_index, a.src_index_len * sizeof(uint32_t)) == 0);
        }
        fold_result_free(NULL, &a);
        fold_result_free(NULL, &b);

        CHECK(fold_segments(NULL, NULL, samples[i], slen, NULL, &a) == FOLD_OK);
        CHECK(fold_segments(mem_t, NULL, samples[i], slen, NULL, &b) == FOLD_OK);
        CHECK(a.text_len == b.text_len && memcmp(a.text, b.text, a.text_len) == 0);
        fold_result_free(NULL, &a);
        fold_result_free(NULL, &b);

        CHECK(fold_fts_tokens(NULL, NULL, samples[i], slen, FOLD_FTS_DEFAULT, NULL, &a) == FOLD_OK);
        CHECK(fold_fts_tokens(mem_t, NULL, samples[i], slen, FOLD_FTS_DEFAULT, NULL, &b) == FOLD_OK);
        CHECK(a.text_len == b.text_len && memcmp(a.text, b.text, a.text_len) == 0);
        fold_result_free(NULL, &a);
        fold_result_free(NULL, &b);

        CHECK(fold_normalize_nfc(NULL, NULL, samples[i], slen, &a) == FOLD_OK);
        CHECK(fold_normalize_nfc(mem_t, NULL, samples[i], slen, &b) == FOLD_OK);
        CHECK(a.text_len == b.text_len && memcmp(a.text, b.text, a.text_len) == 0);
        fold_result_free(NULL, &a);
        fold_result_free(NULL, &b);

        fold_census_info ca = {0};
        fold_census_info cb = {0};
        CHECK(fold_census(NULL, NULL, samples[i], slen, &ca) == FOLD_OK);
        CHECK(fold_census(mem_t, NULL, samples[i], slen, &cb) == FOLD_OK);
        CHECK(ca.positions == cb.positions && ca.product == cb.product && ca.variants == cb.variants &&
              ca.capped == cb.capped && ca.alternate_scalars == cb.alternate_scalars);
    }
}

static void test_tables_from_memory(void) {
    size_t blob_size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &blob_size);

    size_t st_size = fold_tables_storage_size();
    size_t st_align = fold_tables_storage_align();
    CHECK(st_size > 0u && st_align > 0u && (st_align & (st_align - 1u)) == 0u);

    unsigned char *raw_storage = malloc(st_size + st_align + 16u);
    CHECK(raw_storage != NULL);
    uintptr_t base = (uintptr_t)raw_storage;
    size_t pad = (st_align - (base % st_align)) % st_align;
    unsigned char *aligned_storage = raw_storage + pad;

    const fold_tables *mem_t = NULL;
    CHECK(fold_tables_from_memory(blob, blob_size, aligned_storage, st_size, &mem_t) == FOLD_OK);
    CHECK(mem_t != NULL);
    check_tables_match_default(mem_t);

    /* Reject invalid buffers and confirm out-param stays untouched. */
    const fold_tables *sentinel = fold_tables_default();
    const fold_tables *out = sentinel;

    CHECK(fold_tables_from_memory(blob, 12u, aligned_storage, st_size, &out) == FOLD_INVALID_TABLES);
    CHECK(out == sentinel);

    CHECK(fold_tables_from_memory(blob, blob_size - 1u, aligned_storage, st_size, &out) == FOLD_INVALID_TABLES);
    CHECK(out == sentinel);

    blob[0] = 'X';
    CHECK(fold_tables_from_memory(blob, blob_size, aligned_storage, st_size, &out) == FOLD_INVALID_TABLES);
    CHECK(out == sentinel);
    blob[0] = 'M';

    unsigned char orig_ver = blob[4];
    blob[4] = 99u;
    CHECK(fold_tables_from_memory(blob, blob_size, aligned_storage, st_size, &out) == FOLD_INVALID_TABLES);
    CHECK(out == sentinel);
    blob[4] = orig_ver;

    /* Overflowing section size and unaligned section offset. */
    unsigned char corrupt[48];
    memset(corrupt, 0, sizeof corrupt);
    memcpy(corrupt, "MZFT", 4u);
    corrupt[4] = 2u;
    corrupt[12] = 1u;
    memcpy(corrupt + 16u, "POOL", 4u);
    corrupt[20] = 33u;
    corrupt[24] = 4u;
    corrupt[28] = 1u;
    CHECK(fold_tables_from_memory(corrupt, sizeof corrupt, aligned_storage, st_size, &out) == FOLD_INVALID_TABLES);
    CHECK(out == sentinel);

    corrupt[20] = 32u;
    corrupt[24] = 0xFFu;
    corrupt[25] = 0xFFu;
    corrupt[26] = 0xFFu;
    corrupt[27] = 0xFFu;
    corrupt[28] = 16u;
    CHECK(fold_tables_from_memory(corrupt, sizeof corrupt, aligned_storage, st_size, &out) == FOLD_INVALID_TABLES);
    CHECK(out == sentinel);

    /* Bad storage size, bad alignment, and NULL arguments. */
    CHECK(fold_tables_from_memory(NULL, blob_size, aligned_storage, st_size, &out) == FOLD_INVALID_ARGUMENT);
    CHECK(out == sentinel);
    CHECK(fold_tables_from_memory(blob, blob_size, NULL, st_size, &out) == FOLD_INVALID_ARGUMENT);
    CHECK(out == sentinel);
    CHECK(fold_tables_from_memory(blob, blob_size, aligned_storage, st_size, NULL) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_tables_from_memory(blob, blob_size, aligned_storage, st_size - 1u, &out) == FOLD_INVALID_ARGUMENT);
    CHECK(out == sentinel);
    if (st_align > 1u) {
        CHECK(fold_tables_from_memory(blob, blob_size, aligned_storage + 1u, st_size, &out) == FOLD_INVALID_ARGUMENT);
        CHECK(out == sentinel);
    }

    free(raw_storage);
    free(blob);
}

static uint32_t get_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_u32(unsigned char *p, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        p[i] = (unsigned char)(v >> (8 * i));
    }
}

static unsigned char *blob_section(unsigned char *blob, const char *tag) {
    uint32_t count = get_u32(blob + 12u);
    for (uint32_t i = 0; i < count; i++) {
        unsigned char *dir = blob + 16u + (size_t)i * 16u;
        if (memcmp(dir, tag, 4u) == 0) {
            return blob + get_u32(dir + 4u);
        }
    }
    CHECK_MSG(false, tag);
    return NULL;
}

static fold_status load_with_entry(unsigned char *blob, size_t blob_size, void *storage, uint32_t cp, uint32_t entry) {
    unsigned char *slot = blob_section(blob, "BMP ") + (size_t)cp * 4u;
    uint32_t saved = get_u32(slot);
    put_u32(slot, entry);
    const fold_tables *out = NULL;
    fold_status st = fold_tables_from_memory(blob, blob_size, storage, fold_tables_storage_size(), &out);
    put_u32(slot, saved);
    return st;
}

/* Entries that are in range for the pool but would index or recurse out of bounds while folding. */
static void test_tables_reject_bad_entries(void) {
    enum { SCRIPT_HANGUL_ENTRY = 4 | (21 << 3), KIND_EXPAND = 5 };
    size_t size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &size);
    void *storage = malloc(fold_tables_storage_size());
    CHECK(storage != NULL);

    const uint32_t bad_jamo[] = {1u + 19u, 1u + 32u + 21u, 1u + 64u + 28u, 1u + 96u};
    for (size_t i = 0; i < sizeof bad_jamo / sizeof bad_jamo[0]; i++) {
        uint32_t entry = (uint32_t)SCRIPT_HANGUL_ENTRY | (bad_jamo[i] << 15);
        CHECK(load_with_entry(blob, size, storage, 0x1100u, entry) == FOLD_INVALID_TABLES);
    }
    CHECK(load_with_entry(blob, size, storage, 0x1100u, 7u) == FOLD_INVALID_TABLES);

    /* Final jamo index 0 stands for "no final", and a Hangul or kana entry must name its handler. */
    CHECK(load_with_entry(blob, size, storage, 0x11A8u, (uint32_t)SCRIPT_HANGUL_ENTRY | (65u << 15)) ==
          FOLD_INVALID_TABLES);
    CHECK(load_with_entry(blob, size, storage, 0x11A8u, (uint32_t)SCRIPT_HANGUL_ENTRY | (66u << 15)) == FOLD_OK);
    CHECK(load_with_entry(blob, size, storage, 0x1100u, (21u << 3) | (32u << 15)) == FOLD_INVALID_TABLES);
    CHECK(load_with_entry(blob, size, storage, 0x3042u, 19u << 3) == FOLD_INVALID_TABLES);

    /* U+309F expands to U+3088 U+308A, so giving U+3088 the same entry nests the expansion. */
    uint32_t expand = get_u32(blob_section(blob, "BMP ") + 0x309Fu * 4u);
    CHECK((expand & 7u) == (uint32_t)KIND_EXPAND);
    CHECK(load_with_entry(blob, size, storage, 0x3088u, expand) == FOLD_INVALID_TABLES);
    CHECK(load_with_entry(blob, size, storage, 0x309Fu, expand) == FOLD_OK);
    /* Greek letters with accents decompose to U+03B1, so it may not expand either. */
    CHECK(load_with_entry(blob, size, storage, 0x03B1u, expand) == FOLD_INVALID_TABLES);

    free(storage);
    free(blob);
}

static fold_status load_with_u32(unsigned char *blob, size_t blob_size, void *storage, const char *tag, size_t word,
                                 uint32_t value) {
    unsigned char *slot = blob_section(blob, tag) + word * 4u;
    uint32_t saved = get_u32(slot);
    put_u32(slot, value);
    const fold_tables *out = NULL;
    fold_status st = fold_tables_from_memory(blob, blob_size, storage, fold_tables_storage_size(), &out);
    put_u32(slot, saved);
    return st;
}

static void test_tables_reject_bad_rules(void) {
    size_t size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &size);
    void *storage = malloc(fold_tables_storage_size());
    CHECK(storage != NULL);

    CHECK(load_with_u32(blob, size, storage, "META", 16u, FOLD_RULE_NAMES_DIGEST) == FOLD_OK);
    CHECK(load_with_u32(blob, size, storage, "META", 16u, FOLD_RULE_NAMES_DIGEST ^ 1u) == FOLD_INVALID_TABLES);

    size_t last_count = (size_t)(FOLD_RULE_COUNT - 1) * 2u + 1u;
    uint32_t count = get_u32(blob_section(blob, "RDIR") + last_count * 4u);
    CHECK(load_with_u32(blob, size, storage, "RDIR", last_count, count + 1u) == FOLD_INVALID_TABLES);
    CHECK(load_with_u32(blob, size, storage, "RDIR", 0u, UINT32_MAX) == FOLD_INVALID_TABLES);
    CHECK(load_with_u32(blob, size, storage, "UNSP", 0u, 0x80u) == FOLD_OK);
    CHECK(load_with_u32(blob, size, storage, "UNSP", 0u, '0') == FOLD_INVALID_TABLES);
    CHECK(load_with_u32(blob, size, storage, "META", 0u, FOLD_MAX_WORD_LENGTH) == FOLD_OK);
    CHECK(load_with_u32(blob, size, storage, "META", 0u, FOLD_MAX_WORD_LENGTH + 1) == FOLD_INVALID_TABLES);

    /* Sequence text sits in the first field of a record and spelling text in the second. */
    size_t sequence = get_u32(blob_section(blob, "RDIR") + (size_t)FOLD_RULE_FIRST_SEQUENCE * 8u);
    size_t spelling = get_u32(blob_section(blob, "RDIR") + (size_t)FOLD_RULE_FIRST_SPELLING * 8u);
    CHECK(load_with_u32(blob, size, storage, "RULE", sequence * 2u, UINT32_MAX) == FOLD_INVALID_TABLES);
    CHECK(load_with_u32(blob, size, storage, "RULE", spelling * 2u + 1u, UINT32_MAX) == FOLD_INVALID_TABLES);

    free(storage);
    free(blob);
}

static bool same_range(fold_alpha_range a, fold_alpha_range b) {
    return a.begin == b.begin && a.count == b.count;
}

/* The compiled-in view must equal what the loader reads from the same bytes. */
static void test_default_view_matches_loader(void) {
    size_t size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &size);
    fold_tables loaded = {0};
    const fold_tables *parsed = NULL;
    CHECK(fold_tables_from_memory(blob, size, &loaded, sizeof loaded, &parsed) == FOLD_OK);
    const fold_tables *view = fold_tables_default();
    CHECK(view->data_digest == parsed->data_digest && view->profile_flags == parsed->profile_flags);
    CHECK(view->chinese_longest == parsed->chinese_longest && view->thai_longest == parsed->thai_longest);
    CHECK(view->japanese_word_longest == parsed->japanese_word_longest);
    CHECK(view->japanese_name_longest == parsed->japanese_name_longest);
    CHECK(view->japanese_oku_stem_longest == parsed->japanese_oku_stem_longest);
    CHECK(view->japanese_counter_longest == parsed->japanese_counter_longest);
    CHECK(view->abjad_word_longest == parsed->abjad_word_longest);
    CHECK(view->rule_names_digest == parsed->rule_names_digest);
    CHECK(same_range(view->armenian_eastern, parsed->armenian_eastern));
    CHECK(same_range(view->armenian_western, parsed->armenian_western));
    CHECK(same_range(view->latin_styles[0], parsed->latin_styles[0]) &&
          same_range(view->latin_styles[1], parsed->latin_styles[1]));
    CHECK(view->pool_size == parsed->pool_size);
    for (size_t at = offsetof(fold_tables, bmp); at < sizeof loaded; at += sizeof(fold_section)) {
        fold_section a = {0};
        fold_section b = {0};
        memcpy(&a, (const unsigned char *)view + at, sizeof a);
        memcpy(&b, (const unsigned char *)parsed + at, sizeof b);
        CHECK(a.count == b.count && a.rec_size == b.rec_size && a.data - view->pool == b.data - parsed->pool);
    }
    free(blob);
}

/* Text must find itself: every token of either primary-only query form is in the default index form. */
static void check_query_finds_text(const char *text, size_t len) {
    const uint32_t query_forms[] = {FOLD_FTS_NO_ALTERNATES, FOLD_FTS_FOLDED_ONLY | FOLD_FTS_NO_ALTERNATES};
    fold_result index = {0};
    CHECK(fold_fts_tokens(NULL, NULL, text, len, FOLD_FTS_DEFAULT, NULL, &index) == FOLD_OK);
    for (size_t form = 0; form < sizeof query_forms / sizeof query_forms[0]; form++) {
        fold_result query = {0};
        CHECK(fold_fts_tokens(NULL, NULL, text, len, query_forms[form], NULL, &query) == FOLD_OK);
        CHECK_MSG(query.text_len > 0 || index.text_len == 0, text);
        for (char *token = strtok(query.text, " "); token != NULL; token = strtok(NULL, " ")) {
            CHECK_MSG(has_token(index.text, index.text_len, token), text);
        }
        fold_result_free(NULL, &query);
    }
    fold_result_free(NULL, &index);
}

static void check_tokens(const char *text, uint32_t flags, const char *expected) {
    fold_result r = {0};
    CHECK(fold_fts_tokens(NULL, NULL, text, strlen(text), flags, NULL, &r) == FOLD_OK);
    CHECK_MSG(strcmp(r.text, expected) == 0, r.text);
    fold_result_free(NULL, &r);
}

static void test_fts_queries_find_their_text(void) {
    const uint32_t folded_query = FOLD_FTS_FOLDED_ONLY | FOLD_FTS_NO_ALTERNATES;
    check_tokens("3\xE3\x83\xB6\xE6\x9C\x88", folded_query, "3 ke \xE6\x9C\x88");
    check_tokens("Caf\xC3\xA9 Caf\xC3\xA9", folded_query, "cafe");
    check_tokens("Caf\xC3\xA9 Caf\xC3\xA9", FOLD_FTS_SURFACE_ONLY, "Caf\xC3\xA9 Caf\xC3\xA9");

    FILE *cases = fopen(FOLD_CASES_PATH, "rb");
    CHECK(cases != NULL);
    char line[4096];
    size_t checked = 0;
    while (fgets(line, sizeof line, cases) != NULL) {
        size_t len = strcspn(line, "\t\r\n");
        if (line[0] == '#' || len == 0) {
            continue;
        }
        line[len] = '\0';
        check_query_finds_text(line, len);
        checked++;
    }
    CHECK(checked > 300);
    fclose(cases);
}

/* A mark's payload is unused by its own handler, so inside a Hangul run it must not be read as a jamo. */
static void test_marks_are_not_jamo(void) {
    enum { INHERITED_KEEP = 1 << 3, VOWEL_INDEX_30 = 1 + 32 + 30 };
    size_t size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &size);
    put_u32(blob_section(blob, "BMP ") + 0x0301u * 4u, INHERITED_KEEP | (uint32_t)VOWEL_INDEX_30 << 15);
    fold_tables storage = {0};
    const fold_tables *tables = NULL;
    CHECK(fold_tables_from_memory(blob, size, &storage, sizeof storage, &tables) == FOLD_OK);
    static const char *const jamo[] = {"\xE1\x84\x80", "\xE1\x84\x93", "\xE1\x85\xA1"};
    for (size_t i = 0; i < sizeof jamo / sizeof jamo[0]; i++) {
        char marked[8];
        int marked_len = snprintf(marked, sizeof marked, "%s\xCC\x81", jamo[i]);
        fold_result alone = {0};
        fold_result with_mark = {0};
        CHECK(fold_segments(tables, NULL, jamo[i], strlen(jamo[i]), NULL, &alone) == FOLD_OK);
        CHECK(fold_segments(tables, NULL, marked, (size_t)marked_len, NULL, &with_mark) == FOLD_OK);
        CHECK_MSG(alone.text_len > 0 && strncmp(with_mark.text, alone.text, alone.text_len) == 0, with_mark.text);
        fold_result_free(NULL, &alone);
        fold_result_free(NULL, &with_mark);
    }
    free(blob);
}

/* Each pattern was or could be a run some parser rescans; a quadratic scan takes many seconds at this size. */
static void test_long_runs_stay_linear(void) {
    enum { PATTERN_REPEATS = 100000, MAX_SECONDS = 3 };
    static const char *const patterns[] = {
        "\xCC\x96\xCC\x81",         "\xE0\xB8\x81", "\xE0\xBA\x81", "\xE0\xA4\x95\xE0\xA5\x8D",
        "\xE1\x9E\x80\xE1\x9F\x92", "\xE0\xBD\x80", "\xD9\x85",     "\xE1\x84\x80",
    };
    for (size_t i = 0; i < sizeof patterns / sizeof patterns[0]; i++) {
        size_t unit = strlen(patterns[i]);
        size_t len = unit * PATTERN_REPEATS;
        char *text = malloc(len);
        CHECK(text != NULL);
        for (size_t k = 0; k < PATTERN_REPEATS; k++) {
            memcpy(text + k * unit, patterns[i], unit);
        }
        clock_t start = clock();
        fold_result r = {0};
        CHECK(fold_segments(NULL, NULL, text, len, NULL, &r) == FOLD_OK);
        double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
        CHECK_MSG(seconds < (double)MAX_SECONDS, "fold_segments time grows faster than its input");
        fold_result_free(NULL, &r);
        free(text);
    }
}

/* Marks of one combining class keep their order, in short runs and in long ones. */
static void test_equal_class_marks_keep_order(void) {
    static const char marks[] = "\xCC\x81\xCC\x80\xCC\x88\xCC\x82";
    for (size_t repeats = 1; repeats <= 32; repeats *= 2) {
        char src[1 + 32 * (sizeof marks - 1) + 2];
        char expected[sizeof src];
        size_t run = repeats * (sizeof marks - 1);
        src[0] = expected[0] = 'q';
        for (size_t i = 0; i < repeats; i++) {
            memcpy(src + 1 + i * (sizeof marks - 1), marks, sizeof marks - 1);
        }
        memcpy(src + 1 + run, "\xCC\x96", 2);
        memcpy(expected + 1, "\xCC\x96", 2);
        memcpy(expected + 3, src + 1, run);
        fold_result r = {0};
        CHECK(fold_normalize_nfc(NULL, NULL, src, run + 3, &r) == FOLD_OK);
        CHECK(r.text_len == run + 3 && memcmp(r.text, expected, run + 3) == 0);
        fold_result_free(NULL, &r);
    }
}

static size_t parse_scalars(const char **cursor, char *out) {
    size_t len = 0;
    while (**cursor != ';') {
        char *end = NULL;
        uint32_t cp = (uint32_t)strtoul(*cursor, &end, 16);
        CHECK(end != *cursor);
        len += fold_internal_encode_utf8(cp, out + len);
        *cursor = *end == ' ' ? end + 1 : end;
    }
    (*cursor)++;
    return len;
}

/* The official corpus: columns 1 to 3 compose to column 2, columns 4 and 5 to column 4. */
static void test_nfc_conformance(void) {
    enum { COLUMNS = 5, COLUMN_CAP = 128 };
    static const size_t expected_column[COLUMNS] = {1, 1, 1, 3, 3};
    FILE *cases = fopen(NFC_CASES_PATH, "rb");
    CHECK(cases != NULL);
    char line[2048];
    size_t checked = 0;
    while (fgets(line, sizeof line, cases) != NULL) {
        if (line[0] == '#' || line[0] == '@') {
            continue;
        }
        char columns[COLUMNS][COLUMN_CAP];
        size_t lens[COLUMNS];
        const char *cursor = line;
        for (size_t c = 0; c < COLUMNS; c++) {
            lens[c] = parse_scalars(&cursor, columns[c]);
        }
        for (size_t c = 0; c < COLUMNS; c++) {
            size_t want = expected_column[c];
            fold_result r = {0};
            CHECK(fold_normalize_nfc(NULL, NULL, columns[c], lens[c], &r) == FOLD_OK);
            CHECK_MSG(r.text_len == lens[want] && memcmp(r.text, columns[want], lens[want]) == 0, line);
            fold_result_free(NULL, &r);
        }
        checked++;
    }
    CHECK(checked > 19000);
    fclose(cases);
}

static void test_long_mark_run_is_canonical(void) {
    enum { PAIRS = 40 };
    char src[1 + PAIRS * 4];
    char expected[1 + PAIRS * 4];
    src[0] = 'q';
    expected[0] = 'q';
    for (size_t i = 0; i < PAIRS; i++) {
        memcpy(src + 1 + i * 4, "\xCC\x81\xCC\x96", 4);
        memcpy(expected + 1 + i * 2, "\xCC\x96", 2);
        memcpy(expected + 1 + PAIRS * 2 + i * 2, "\xCC\x81", 2);
    }
    fold_result r = {0};
    CHECK(fold_normalize_nfc(NULL, NULL, src, sizeof src, &r) == FOLD_OK);
    CHECK(r.text_len == sizeof expected && memcmp(r.text, expected, sizeof expected) == 0);
    fold_result_free(NULL, &r);
}

static void test_arena_and_oom(void) {
    unsigned char *backing = malloc(262144u);
    CHECK(backing != NULL);
    fold_arena arena = {0};
    fold_allocator alloc = fold_arena_allocator(&arena, backing, 262144u);

    const char *src = "\xE6\x9D\xB1\xE4\xBA\xAC\xE3\x81\xAE\xE5\xA4\x9C";
    fold_all_result all = {0};
    CHECK(fold_all(NULL, &alloc, src, strlen(src), NULL, &all) == FOLD_OK);
    CHECK(all.count == 4u);
    CHECK(all_contains(&all, "tokyonoyoru"));
    fold_all_free(&alloc, &all);

    fold_arena_reset(&arena);
    CHECK(arena.offset == 0u);

    /* Exhaust tiny arenas and confirm out-parameters stay untouched on FOLD_NO_MEMORY. */
    const size_t tiny_caps[] = {0u, 4u, 16u, 32u, 64u};
    for (size_t i = 0; i < sizeof tiny_caps / sizeof tiny_caps[0]; i++) {
        fold_arena small_arena = {0};
        fold_allocator small_alloc = fold_arena_allocator(&small_arena, backing, tiny_caps[i]);

        char sentinel_char = 'Z';
        fold_result res = {
            .text = &sentinel_char,
            .text_len = 77u,
            .text_cap = 88u,
            .src_index = NULL,
            .src_index_len = 99u,
            .src_index_cap = 111u,
        };
        fold_status st = fold_segments(NULL, &small_alloc, src, strlen(src), NULL, &res);
        CHECK(st == FOLD_NO_MEMORY);
        CHECK(res.text == &sentinel_char && res.text_len == 77u && res.text_cap == 88u && res.src_index_len == 99u);
    }

    free(backing);
}

static void test_fts_tokens(void) {
    fold_result r = {0};

    /* Chinese: syllable + compound + character surface tokens. */
    const char *music = "\xE9\x9F\xB3\xE4\xB9\x90";
    CHECK(fold_fts_tokens(NULL, NULL, music, strlen(music), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(memchr(r.text, FOLD_SEGMENT_SEPARATOR, r.text_len) == NULL);
    CHECK(has_token(r.text, r.text_len, "yin"));
    CHECK(has_token(r.text, r.text_len, "yue"));
    CHECK(has_token(r.text, r.text_len, "yinyue"));
    CHECK(has_token(r.text, r.text_len, "\xE9\x9F\xB3"));
    CHECK(has_token(r.text, r.text_len, "\xE4\xB9\x90"));
    fold_result_free(NULL, &r);

    /* Japanese: 東京の夜, 夜に駆ける, 生きる, 美しい, 花々, 東京事変. */
    const char *jp = "\xE6\x9D\xB1\xE4\xBA\xAC\xE3\x81\xAE\xE5\xA4\x9C";
    CHECK(fold_fts_tokens(NULL, NULL, jp, strlen(jp), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(memchr(r.text, FOLD_SEGMENT_SEPARATOR, r.text_len) == NULL);
    CHECK(has_token(r.text, r.text_len, "tokyonoyoru") && has_token(r.text, r.text_len, "tokyo"));
    fold_result_free(NULL, &r);

    const char *yoru_kakeru = "\xE5\xA4\x9C\xE3\x81\xAB\xE9\xA7\x86\xE3\x81\x91\xE3\x82\x8B";
    CHECK(fold_fts_tokens(NULL, NULL, yoru_kakeru, strlen(yoru_kakeru), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "yoru") && has_token(r.text, r.text_len, "kakeru"));
    CHECK(has_token(r.text, r.text_len, "yorunikakeru"));
    fold_result_free(NULL, &r);

    const char *ikiru = "\xE7\x94\x9F\xE3\x81\x8D\xE3\x82\x8B";
    CHECK(fold_fts_tokens(NULL, NULL, ikiru, strlen(ikiru), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "ikiru"));
    fold_result_free(NULL, &r);

    const char *utsukushii = "\xE7\xBE\x8E\xE3\x81\x97\xE3\x81\x84";
    CHECK(fold_fts_tokens(NULL, NULL, utsukushii, strlen(utsukushii), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "utsukushii"));
    fold_result_free(NULL, &r);

    const char *hanabana = "\xE8\x8A\xB1\xE3\x80\x85";
    CHECK(fold_fts_tokens(NULL, NULL, hanabana, strlen(hanabana), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "hanabana") && has_token(r.text, r.text_len, "huahua"));
    fold_result_free(NULL, &r);

    const char *jihen = "\xE6\x9D\xB1\xE4\xBA\xAC\xE4\xBA\x8B\xE5\xA4\x89";
    CHECK(fold_fts_tokens(NULL, NULL, jihen, strlen(jihen), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "toukyoujihen") && has_token(r.text, r.text_len, "tokyojihen"));
    fold_result_free(NULL, &r);

    /* Tied Chinese polyphone FTS: 音樂觀 emits both yinleguan and yinyueguan. */
    const char *yinyueguan = "\xE9\x9F\xB3\xE6\xA8\x82\xE8\xA7\x80";
    CHECK(fold_fts_tokens(NULL, NULL, yinyueguan, strlen(yinyueguan), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "yinleguan") && has_token(r.text, r.text_len, "yinyueguan"));
    fold_result_free(NULL, &r);

    /* Thai: สวัสดี emits joined tokens and intact surface clusters. */
    const char *thai = "\xE0\xB8\xAA\xE0\xB8\xA7\xE0\xB8\xB1\xE0\xB8\xAA\xE0\xB8\x94\xE0\xB8\xB5";
    CHECK(fold_fts_tokens(NULL, NULL, thai, strlen(thai), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(memchr(r.text, FOLD_SEGMENT_SEPARATOR, r.text_len) == NULL);
    CHECK(has_token(r.text, r.text_len, "sawatdi"));
    CHECK(has_token(r.text, r.text_len, "sawasdee"));
    CHECK(!has_token(r.text, r.text_len, "\xE0\xB8\xB1"));
    fold_result_free(NULL, &r);

    /* Tibetan: བོད་སྐད་ emits tsheg-split syllables and Wylie tokens. */
    const char *tibetan =
        "\xE0\xBD\x96\xE0\xBD\xBC\xE0\xBD\x91\xE0\xBC\x8B\xE0\xBD\xA6\xE0\xBE\x90\xE0\xBD\x91\xE0\xBC\x8B";
    CHECK(fold_fts_tokens(NULL, NULL, tibetan, strlen(tibetan), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "bod") && has_token(r.text, r.text_len, "skad"));
    CHECK(has_token(r.text, r.text_len, "bodskad"));
    CHECK(!has_token(r.text, r.text_len, "\xE0\xBC\x8B"));
    fold_result_free(NULL, &r);
}

static void test_fts_tokens_latin(void) {
    check_tokens("Hello", FOLD_FTS_DEFAULT, "hello");
    check_tokens("Hello, hello AB12", FOLD_FTS_DEFAULT, "hello ab12");
    check_tokens("Hello, hello AB12", FOLD_FTS_SURFACE_ONLY, "Hello hello AB12");
    check_tokens("Can't", FOLD_FTS_DEFAULT, "can t cant");
    check_tokens("Can't", FOLD_FTS_SURFACE_ONLY, "Can t Cant");
    check_tokens("--", FOLD_FTS_DEFAULT, "");
    fold_result r = {0};

    /* Apostrophe elision: O'Connor, N'Dour, Hawaiʻi. */
    const char *oconnor = "Sin\xC3\xA9"
                          "ad O'Connor";
    CHECK(fold_fts_tokens(NULL, NULL, oconnor, strlen(oconnor), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "sinead") && has_token(r.text, r.text_len, "oconnor"));
    fold_result_free(NULL, &r);

    const char *ndour = "Youssou N'Dour";
    CHECK(fold_fts_tokens(NULL, NULL, ndour, strlen(ndour), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "youssou") && has_token(r.text, r.text_len, "ndour"));
    fold_result_free(NULL, &r);

    const char *hawaii = "Hawai\xCA\xBBi";
    CHECK(fold_fts_tokens(NULL, NULL, hawaii, strlen(hawaii), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "hawaii"));
    fold_result_free(NULL, &r);

    /* Portuguese surface vs folded: país vs pai, recomendação. */
    const char *pais = "pa\xC3\xADs";
    CHECK(fold_fts_tokens(NULL, NULL, pais, strlen(pais), FOLD_FTS_SURFACE_ONLY, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, pais));
    CHECK(!has_token(r.text, r.text_len, "pai"));
    fold_result_free(NULL, &r);

    const char *rec = "recomenda\xC3\xA7\xC3\xA3o";
    CHECK(fold_fts_tokens(NULL, NULL, rec, strlen(rec), FOLD_FTS_SURFACE_ONLY, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, rec));
    CHECK(!has_token(r.text, r.text_len, "recomendacao"));
    fold_result_free(NULL, &r);

    CHECK(fold_fts_tokens(NULL, NULL, rec, strlen(rec), FOLD_FTS_FOLDED_ONLY, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "recomendacao"));
    CHECK(!has_token(r.text, r.text_len, rec));
    fold_result_free(NULL, &r);

    /* Query mode FOLD_FTS_NO_ALTERNATES suppresses alternate spellings. */
    const char *muller = "M\xC3\xBCller";
    CHECK(fold_fts_tokens(NULL, NULL, muller, strlen(muller), FOLD_FTS_DEFAULT, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "muller") && has_token(r.text, r.text_len, "mueller"));
    fold_result_free(NULL, &r);

    CHECK(fold_fts_tokens(NULL, NULL, muller, strlen(muller), FOLD_FTS_FOLDED_ONLY | FOLD_FTS_NO_ALTERNATES, NULL,
                          &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "muller"));
    CHECK(!has_token(r.text, r.text_len, "mueller") && !has_token(r.text, r.text_len, "miller"));
    fold_result_free(NULL, &r);
}

static void test_invalid_utf8(void) {
    static const struct {
        const char *bytes;
        size_t len;
    } cases[] = {
        {"\xC0\xAF", 2u},
        {"\xE0\x80\xAF", 3u},
        {"\xF0\x80\x80\xAF", 4u},
        {"\xED\xA0\x80", 3u},
        {"\xED\xBF\xBF", 3u},
        {"\xF4\x90\x80\x80", 4u},
        {"\xF5\x80\x80\x80", 4u},
        {"\xC3", 1u},
        {"\xE2\x82", 2u},
        {"\xF0\x9F\x8E", 3u},
        {"a\x80"
         "b\xBF"
         "c",
         5u},
    };
    const char *fffd = "\xEF\xBF\xBD";

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        fold_result r = {0};
        CHECK(fold_primary(NULL, NULL, cases[i].bytes, cases[i].len, &r) == FOLD_OK);
        CHECK(strstr(r.text, fffd) != NULL);
        CHECK(r.src_index_len == utf8_scalar_count(r.text, r.text_len));
        fold_result_free(NULL, &r);

        CHECK(fold_segments(NULL, NULL, cases[i].bytes, cases[i].len, NULL, &r) == FOLD_OK);
        CHECK(strstr(r.text, fffd) != NULL);
        fold_result_free(NULL, &r);

        CHECK(fold_normalize_nfc(NULL, NULL, cases[i].bytes, cases[i].len, &r) == FOLD_OK);
        CHECK(strstr(r.text, fffd) != NULL);
        fold_result_free(NULL, &r);
    }
}

static void test_profile_flags(void) {
    uint32_t flags = fold_tables_profile_flags(NULL);
#ifdef FOLD_USE_CORE_TABLES
    CHECK((flags & FOLD_PROFILE_UNLICENSE_CORE) != 0u);
    CHECK((flags & FOLD_PROFILE_FULL) == 0u);
    check_text_eq("\xE9\x9F\xB3\xE6\xA8\x82", "\xE9\x9F\xB3\xE4\xB9\x90", __LINE__);
    check_text_eq("\xE6\x9D\xB1\xE4\xBA\xAC", "\xE4\xB8\x9C\xE4\xBA\xAC", __LINE__);
#else
    CHECK((flags & FOLD_PROFILE_FULL) != 0u);
    CHECK((flags & FOLD_PROFILE_UNLICENSE_CORE) == 0u);
    /* Rare-tier and Unihan coverage in full profile: 滙豐, 靚, 頦, 髙橋. */
    {
        static const struct {
            const char *in;
            const char *exp;
        } full_cases[] = {
            {"\xE6\xBB\x99\xE8\xB1\x90", "\xE6\xB1\x87\xE4\xB8\xB0\x1F"
                                         "huifeng"},
            {"\xE9\x9D\x9A", "\xE9\x9D\x93\x1F"
                             "jing\x1F"
                             "liang"},
            {"\xE9\xA0\xA6", "\xE9\xA2\x8F\x1F"
                             "hai\x1F"
                             "ke"},
            {"\xE9\xAB\x99\xE6\xA9\x8B", "\xE9\xAB\x99\xE6\xA1\xA5\x1F"
                                         "takahashi\x1F"
                                         "gaoqiao"},
        };
        for (size_t i = 0; i < sizeof full_cases / sizeof full_cases[0]; i++) {
            fold_result r = {0};
            CHECK(fold_segments(NULL, NULL, full_cases[i].in, strlen(full_cases[i].in), NULL, &r) == FOLD_OK);
            CHECK(strcmp(r.text, full_cases[i].exp) == 0);
            fold_result_free(NULL, &r);
        }
    }
#endif
    /* JVAR works in both profiles: 髙橋 always emits takahashi. */
    {
        const char *takahashi = "\xE9\xAB\x99\xE6\xA9\x8B";
        fold_result r = {0};
        CHECK(fold_segments(NULL, NULL, takahashi, strlen(takahashi), NULL, &r) == FOLD_OK);
        CHECK(strstr(r.text, "\x1F"
                             "takahashi") != NULL);
        fold_result_free(NULL, &r);
    }
    CHECK(fold_version() > 0u);
    uint64_t sig = fold_cache_signature(NULL, NULL);
    CHECK(sig != 0u && sig == fold_cache_signature(NULL, NULL));
}

static fold_convention_set named(const char *name) {
    fold_convention_set set = {0};
    CHECK_MSG(fold_conventions_find(NULL, name, strlen(name), &set) == FOLD_OK, name);
    return set;
}

/* The primary fold and the readings that the named conventions give, separated by '|'. */
static void check_chosen(const char *text, const char *names, const char *expected) {
    fold_convention_set set = {0};
    for (const char *name = names; *name != '\0';) {
        size_t len = strcspn(name, " ");
        CHECK_MSG(fold_conventions_find(NULL, name, len, &set) == FOLD_OK, name);
        name += len + (name[len] == ' ');
    }
    fold_options options = {.conventions = &set};
    fold_result r = {0};
    CHECK(fold_segments(NULL, NULL, text, strlen(text), &options, &r) == FOLD_OK);
    for (size_t i = 0; i < r.text_len; i++) {
        r.text[i] = r.text[i] == '\x1F' ? '|' : r.text[i];
    }
    CHECK_MSG(strcmp(r.text, expected) == 0, r.text);
    fold_result_free(NULL, &r);
}

static void test_choosing_conventions(void) {
    check_chosen("Müller", "", "muller");
    check_chosen("Müller", "latin-german", "muller|mueller");
    check_chosen("Müller", "latin-u-as-i", "muller|miller");
    check_chosen("Müller", "pt", "muller|miller");
    check_chosen("Müller", "de en", "muller|mueller|miller");
    check_chosen("Müller", "hu", "muller");
    check_chosen("Đorđe", "sr", "dorde|djordje");
    check_chosen("東京", "japanese-hepburn", "东京|tokyo");
    check_chosen("東京", "ja", "东京|toukyou|tokyo");
    check_chosen("東京", "zh", "东京|dongjing");
    check_chosen("東京", "de", "东京");
    check_chosen("重庆", "chinese-pinyin", "重庆|chongqing");
    check_chosen("Чайковский", "cyrillic-common", "chaikovskii|chaykovskiy");

    static const char thai[] = "สวัสดี";
    fold_convention_set japanese = named("ja");
    fold_options options = {.conventions = &japanese};
    fold_result r = {0};
    CHECK(fold_fts_tokens(NULL, NULL, thai, sizeof thai - 1, FOLD_FTS_DEFAULT, &options, &r) == FOLD_OK);
    CHECK_MSG(!has_token(r.text, r.text_len, "sawasdee") && !has_token(r.text, r.text_len, "sawatdi"), r.text);
    fold_result_free(NULL, &r);
}

/* Each alternate names the conventions behind it, and choosing only those gives the reading back. */
static void check_reading_provenance(const char *text) {
    fold_all_result all = {0};
    CHECK(fold_all(NULL, NULL, text, strlen(text), NULL, &all) == FOLD_OK);
    CHECK(fold_conventions_is_empty(&all.items[0].conventions));
    for (size_t i = 1; i < all.count; i++) {
        const fold_result *reading = &all.items[i];
        CHECK_MSG(!fold_conventions_is_empty(&reading->conventions), reading->text);
        fold_options options = {.conventions = &reading->conventions};
        fold_all_result chosen = {0};
        CHECK(fold_all(NULL, NULL, text, strlen(text), &options, &chosen) == FOLD_OK);
        CHECK_MSG(chosen.count <= all.count && all_contains(&chosen, reading->text), reading->text);
        fold_all_free(NULL, &chosen);
    }
    fold_all_free(NULL, &all);
}

static void test_readings_name_their_conventions(void) {
    static const char *const texts[] = {
        "Müller Ørsted Đorđe",
        "Γιώργος",
        "Чайковский",
        "Երևան",
        "שלום",
        "محمد",
        "ܫܠܡܐ",
        "ދިވެހި",
        "राम",
        "สวัสดี",
        "ວຽງຈັນ",
        "བོད་ཡིག",
        "東京",
        "重庆",
        "독립",
        "坂本龍一",
        "Müller 東京",
        "Müller Чайковский שלום 行行行",
        "東京と重庆 Müller Γιώργος",
        "행행 行行 สวัสดี राम",
        "Đăng γι ч 行行行都",
    };
    fold_convention_set seen = {0};
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        check_reading_provenance(texts[i]);
        fold_all_result all = {0};
        CHECK(fold_all(NULL, NULL, texts[i], strlen(texts[i]), NULL, &all) == FOLD_OK);
        for (size_t k = 0; k < all.count; k++) {
            seen.bits[0] |= all.items[k].conventions.bits[0];
        }
        fold_all_free(NULL, &all);
    }
    size_t used = 0;
    for (size_t i = 0; i < fold_convention_count(NULL); i++) {
        fold_convention c;
        CHECK(fold_convention_at(NULL, i, &c) == FOLD_OK && c.name_len > 0 && c.summary_len > 0 && c.languages_len > 0);
        used += fold_conventions_has(&seen, c.id);
    }
    CHECK(used >= 24);
}

static void test_convention_arguments(void) {
    fold_convention_set set = {0};
    fold_convention c;
    CHECK(fold_conventions_find(NULL, "klingon", 7, &set) == FOLD_INVALID_ARGUMENT && fold_conventions_is_empty(&set));
    CHECK(fold_conventions_find(NULL, "", 0, &set) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_conventions_find(NULL, NULL, 0, &set) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_convention_at(NULL, fold_convention_count(NULL), &c) == FOLD_INVALID_ARGUMENT);

    fold_convention_set all = fold_conventions_all();
    fold_convention_set german = named("latin-german");
    fold_convention_set without = fold_conventions_all();
    fold_conventions_remove(&without, 0);
    CHECK(fold_conventions_has(&german, 0) && !fold_conventions_has(&without, 0));
    CHECK(!fold_conventions_has(&all, FOLD_MAX_CONVENTIONS));
    uint64_t signature = fold_cache_signature(NULL, NULL);
    CHECK(fold_cache_signature(NULL, &(fold_options){.conventions = &all}) == signature);
    CHECK(fold_cache_signature(NULL, &(fold_options){0}) == signature);
    CHECK(fold_cache_signature(NULL, &(fold_options){.conventions = &without}) != signature);
    CHECK(fold_cache_signature(NULL, &(fold_options){.conventions = &german}) !=
          fold_cache_signature(NULL, &(fold_options){.conventions = &without}));

    fold_options unknown = {.reserved = {0, 1}};
    fold_result r = {0};
    fold_all_result readings = {0};
    CHECK(fold_segments(NULL, NULL, "a\xC3\xBC", 3, &unknown, &r) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_fts_tokens(NULL, NULL, "a", 1, FOLD_FTS_DEFAULT, &unknown, &r) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_all(NULL, NULL, "a", 1, &unknown, &readings) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_cache_signature(NULL, &unknown) == 0);
}

/* A text of many runs reads each the same way as the run alone, in every reading that shares it. */
static void test_shared_runs_match_lone_runs(void) {
    static const char text[] = "Чай 東京 Чай 東京 Чай";
    fold_convention_set set = named("cyrillic-common");
    fold_convention_set pinyin = named("chinese-pinyin");
    fold_internal_conventions_join(&set, &pinyin);
    fold_all_result all = {0};
    CHECK(fold_all(NULL, NULL, text, sizeof text - 1, &(fold_options){.conventions = &set}, &all) == FOLD_OK);
    CHECK(all.count == 4);
    const fold_result *both = all_find(&all, "chay dongjing chay dongjing chay");
    CHECK(both != NULL && memcmp(&both->conventions, &set, sizeof set) == 0);
    static const uint32_t expected[] = {0, 0, 1,  2,  3,  4,  4,  4,  4,  5,  5,  5,  5,  6,  7,  7,
                                        8, 9, 10, 11, 11, 11, 11, 12, 12, 12, 12, 13, 14, 14, 15, 16};
    check_src_index_eq(both, expected, sizeof expected / sizeof expected[0], __LINE__);
    fold_all_free(NULL, &all);
}

static int compare_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* Many choices, each of which can give different output, have different signatures. */
static void test_choices_have_distinct_signatures(void) {
    enum { CHOICES = 1 << 16 };
    uint64_t *seen = malloc(CHOICES * sizeof *seen);
    CHECK(seen != NULL);
    for (size_t i = 0; i < CHOICES; i++) {
        fold_convention_set set = {.bits = {i | (uint64_t)i << 17}};
        seen[i] = fold_cache_signature(NULL, &(fold_options){.conventions = &set});
    }
    qsort(seen, CHOICES, sizeof *seen, compare_u64);
    for (size_t i = 1; i < CHOICES; i++) {
        CHECK(seen[i] != seen[i - 1]);
    }
    free(seen);
}

/* A letter that both Vietnamese and another language's convention use still tells that a text is Vietnamese. */
static void test_vietnamese_letter_with_an_alternate(void) {
    enum { SCRIPT_SHIFT = 3, SCRIPT_BITS = 31 << SCRIPT_SHIFT };
    size_t size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &size);
    unsigned char *slot = blob_section(blob, "BMP ") + 0x0103u * 4u;
    CHECK(fold_script_of(get_u32(slot)) == FOLD_SCRIPT_LATIN_VI);
    put_u32(slot, (get_u32(slot) & ~(uint32_t)SCRIPT_BITS) | (uint32_t)FOLD_SCRIPT_LATIN_VI_ALT << SCRIPT_SHIFT);
    fold_tables storage = {0};
    const fold_tables *tables = NULL;
    CHECK(fold_tables_from_memory(blob, size, &storage, sizeof storage, &tables) == FOLD_OK);
    static const char dang[] = "\xC4\x90\xC4\x83ng";
    fold_result r = {0};
    CHECK(fold_segments(tables, NULL, dang, sizeof dang - 1, NULL, &r) == FOLD_OK);
    CHECK_MSG(strcmp(r.text, "dang") == 0, r.text);
    fold_result_free(NULL, &r);
    free(blob);
}

static void test_tables_reject_bad_conventions(void) {
    size_t size = 0;
    unsigned char *blob = load_mzft_bytes_from_inc(FOLD_TABLE_INC_PATH, &size);
    void *storage = malloc(fold_tables_storage_size());
    CHECK(storage != NULL);
    CHECK(load_with_u32(blob, size, storage, "CONV", 0u, 0u) == FOLD_OK);
    CHECK(load_with_u32(blob, size, storage, "CONV", 0u, 1u) == FOLD_INVALID_TABLES); /* repeated id */
    CHECK(load_with_u32(blob, size, storage, "CONV", 1u, UINT32_MAX) == FOLD_INVALID_TABLES); /* script */
    CHECK(load_with_u32(blob, size, storage, "CONV", 2u, 0u) == FOLD_INVALID_TABLES); /* reading */
    CHECK(load_with_u32(blob, size, storage, "CONV", 2u, 4u) == FOLD_INVALID_TABLES);
    CHECK(load_with_u32(blob, size, storage, "CONV", 4u, UINT32_MAX) == FOLD_INVALID_TABLES); /* name */
    size_t last = (fold_convention_count(NULL) - 1) * 7u;
    CHECK(load_with_u32(blob, size, storage, "CONV", last, FOLD_MAX_CONVENTIONS) == FOLD_INVALID_TABLES);
    /* A Latin spelling must name a convention that has a record. */
    size_t rule = get_u32(blob_section(blob, "META") + 9u * 4u) * 4u + 1u;
    CHECK(load_with_u32(blob, size, storage, "ALPH", rule, 0u) == FOLD_OK);
    CHECK(load_with_u32(blob, size, storage, "ALPH", rule, FOLD_MAX_CONVENTIONS - 1) == FOLD_INVALID_TABLES);
    free(storage);
    free(blob);
}

int main(void) {
    test_profile_flags();
    test_golden_corpus();
    test_src_index_basic();
    test_src_index_scripts_and_astral();
    test_src_index_alternates();
    test_nfc_invariants();
    test_astral_han();
    test_census_and_polyphones();
    test_tables_from_memory();
    test_tables_reject_bad_entries();
    test_default_view_matches_loader();
    test_tables_reject_bad_rules();
    test_tables_reject_bad_conventions();
    test_choosing_conventions();
    test_readings_name_their_conventions();
    test_convention_arguments();
    test_shared_runs_match_lone_runs();
    test_choices_have_distinct_signatures();
    test_vietnamese_letter_with_an_alternate();
    test_marks_are_not_jamo();
    test_long_runs_stay_linear();
    test_long_mark_run_is_canonical();
    test_equal_class_marks_keep_order();
    test_nfc_conformance();
    test_arena_and_oom();
    test_fts_tokens();
    test_fts_tokens_latin();
    test_fts_queries_find_their_text();
    test_invalid_utf8();
    printf("test_fold: all checks passed\n");
    return 0;
}
