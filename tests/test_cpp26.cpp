#include "fold.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

static void check(bool cond, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL test_cpp26.cpp:%d\n", line);
        std::exit(1);
    }
}

static bool has_token(std::string_view tokens, std::string_view needle) {
    std::size_t pos = 0;
    while (pos < tokens.size()) {
        while (pos < tokens.size() && tokens[pos] == ' ') {
            pos++;
        }
        std::size_t start = pos;
        while (pos < tokens.size() && tokens[pos] != ' ') {
            pos++;
        }
        if (pos > start && tokens.substr(start, pos - start) == needle) {
            return true;
        }
    }
    return false;
}

static void test_primary_and_text() {
    const std::string_view src = "Cr\xC3\xA8me br\xC3\xBBl\xC3\xA9"
                                 "e";
    fold_result txt{};
    check(fold_text(nullptr, nullptr, src.data(), src.size(), &txt) == FOLD_OK, __LINE__);
    check(std::string_view(txt.text, txt.text_len) == "creme brulee", __LINE__);
    check(txt.src_index == nullptr && txt.src_index_len == 0, __LINE__);
    fold_result_free(nullptr, &txt);

    const std::string_view sharp = "a\xC3\x9F"
                                   "b";
    fold_result pri{};
    check(fold_primary(nullptr, nullptr, sharp.data(), sharp.size(), &pri) == FOLD_OK, __LINE__);
    check(std::string_view(pri.text, pri.text_len) == "assb", __LINE__);
    check(pri.src_index_len == 4, __LINE__);
    check(pri.src_index[0] == 0 && pri.src_index[1] == 1 && pri.src_index[2] == 1 && pri.src_index[3] == 2, __LINE__);
    fold_result_free(nullptr, &pri);
}

static void test_segments_and_all() {
    const std::string_view muller = "M\xC3\xBC"
                                    "ller";
    fold_result seg{};
    check(fold_segments(nullptr, nullptr, muller.data(), muller.size(), nullptr, &seg) == FOLD_OK, __LINE__);
    const std::string expected =
        std::string("muller") + FOLD_SEGMENT_SEPARATOR + "mueller" + FOLD_SEGMENT_SEPARATOR + "miller";
    check(std::string_view(seg.text, seg.text_len) == expected, __LINE__);
    fold_result_free(nullptr, &seg);

    const std::string_view tokyo = "\xE6\x9D\xB1\xE4\xBA\xAC";
    fold_all_result all{};
    check(fold_all(nullptr, nullptr, tokyo.data(), tokyo.size(), nullptr, &all) == FOLD_OK, __LINE__);
    check(all.count == 4, __LINE__);
    check(std::string_view(all.items[0].text, all.items[0].text_len) == "\xE4\xB8\x9C\xE4\xBA\xAC", __LINE__);
    check(std::string_view(all.items[1].text, all.items[1].text_len) == "toukyou", __LINE__);
    check(std::string_view(all.items[2].text, all.items[2].text_len) == "tokyo", __LINE__);
    check(std::string_view(all.items[3].text, all.items[3].text_len) == "dongjing", __LINE__);
    check(all.items[2].src_index_len == 5, __LINE__);
    check(all.items[2].src_index[0] == 0 && all.items[2].src_index[1] == 0 && all.items[2].src_index[2] == 1 &&
              all.items[2].src_index[3] == 1 && all.items[2].src_index[4] == 1,
          __LINE__);
    fold_all_free(nullptr, &all);
}

static void test_fts_and_census() {
    const std::string_view music = "\xE9\x9F\xB3\xE4\xB9\x90";
    fold_result fts{};
    check(fold_fts_tokens(nullptr, nullptr, music.data(), music.size(), FOLD_FTS_DEFAULT, nullptr, &fts) == FOLD_OK,
          __LINE__);
    const std::string_view view(fts.text, fts.text_len);
    check(view.find(FOLD_SEGMENT_SEPARATOR) == std::string_view::npos, __LINE__);
    check(has_token(view, "yin") && has_token(view, "yue") && has_token(view, "yinyue"), __LINE__);
    fold_result_free(nullptr, &fts);

    const std::string_view muller = "M\xC3\xBC"
                                    "ller";
    fold_result qtok{};
    check(fold_fts_tokens(nullptr, nullptr, muller.data(), muller.size(), FOLD_FTS_FOLDED_ONLY | FOLD_FTS_NO_ALTERNATES,
                          nullptr, &qtok) == FOLD_OK,
          __LINE__);
    const std::string_view qview(qtok.text, qtok.text_len);
    check(has_token(qview, "muller") && !has_token(qview, "mueller"), __LINE__);
    fold_result_free(nullptr, &qtok);

    const std::string_view three = "\xE9\x83\xBD\xE9\x83\xBD\xE9\x83\xBD";
    fold_census_info info{};
    check(fold_census(nullptr, nullptr, three.data(), three.size(), &info) == FOLD_OK, __LINE__);
    check(info.positions == 3 && info.product == 8 && info.variants == 8 && !info.capped, __LINE__);
}

static void test_arena_and_nfc() {
    alignas(16) std::array<unsigned char, 65536> buf{};
    fold_arena arena{};
    fold_allocator alloc = fold_arena_allocator(&arena, buf.data(), buf.size());

    const std::string_view nfd = "e\xCC\x81";
    fold_result nfc{};
    check(fold_normalize_nfc(nullptr, &alloc, nfd.data(), nfd.size(), &nfc) == FOLD_OK, __LINE__);
    check(std::string_view(nfc.text, nfc.text_len) == "\xC3\xA9", __LINE__);
    fold_result_free(&alloc, &nfc);
    fold_arena_reset(&arena);
    check(arena.offset == 0, __LINE__);
}

int main() {
    check(fold_version() > 0, __LINE__);
    const uint64_t sig = fold_cache_signature(nullptr, nullptr);
    check(sig != 0 && sig == fold_cache_signature(nullptr, nullptr), __LINE__);
    check(fold_tables_profile_flags(nullptr) != 0, __LINE__);

    test_primary_and_text();
    test_segments_and_all();
    test_fts_and_census();
    test_arena_and_nfc();

    std::printf("test_cpp26: all checks passed\n");
    return 0;
}
