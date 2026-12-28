#include "check.h"
#include "fold.h"
#include "fold_internal.h"

/* Text must find itself: every token of either primary-only query form is in the default index form. */
static void check_query_finds_text(const char *text, size_t len) {
    const uint32_t query_forms[] = {FOLD_TOKEN_CHARACTER | FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED,
                                    FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED};
    fold_result index = {0};
    CHECK(token_text(NULL, text, len, FOLD_TOKENS_INDEX, NULL, &index) == FOLD_OK);
    for (size_t form = 0; form < sizeof query_forms / sizeof query_forms[0]; form++) {
        fold_result query = {0};
        CHECK(token_text(NULL, text, len, query_forms[form], NULL, &query) == FOLD_OK);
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
    CHECK(token_text(NULL, text, strlen(text), flags, NULL, &r) == FOLD_OK);
    CHECK_MSG(strcmp(r.text, expected) == 0, r.text);
    fold_result_free(NULL, &r);
}

static void test_tokens_queries_find_their_text(void) {
    const uint32_t folded_query = FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED;
    check_tokens("3\xE3\x83\xB6\xE6\x9C\x88", folded_query, "3 ke \xE6\x9C\x88");
    check_tokens("Caf\xC3\xA9 Caf\xC3\xA9", folded_query, "cafe cafe");
    check_tokens("Caf\xC3\xA9 Caf\xC3\xA9", FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED, "Caf\xC3\xA9 Caf\xC3\xA9");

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

static void test_tokens_of(void) {
    fold_result r = {0};

    /* Chinese: syllable + compound + character surface tokens. */
    const char *music = "\xE9\x9F\xB3\xE4\xB9\x90";
    CHECK(token_text(NULL, music, strlen(music), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(memchr(r.text, FOLD_SEGMENT_SEPARATOR, r.text_len) == NULL);
    CHECK(has_token(r.text, r.text_len, "yin"));
    CHECK(has_token(r.text, r.text_len, "yue"));
    CHECK(has_token(r.text, r.text_len, "yinyue"));
    CHECK(has_token(r.text, r.text_len, "\xE9\x9F\xB3"));
    CHECK(has_token(r.text, r.text_len, "\xE4\xB9\x90"));
    fold_result_free(NULL, &r);

    /* Japanese: 東京の夜, 夜に駆ける, 生きる, 美しい, 花々, 東京事変. */
    const char *jp = "\xE6\x9D\xB1\xE4\xBA\xAC\xE3\x81\xAE\xE5\xA4\x9C";
    CHECK(token_text(NULL, jp, strlen(jp), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(memchr(r.text, FOLD_SEGMENT_SEPARATOR, r.text_len) == NULL);
    CHECK(has_token(r.text, r.text_len, "tokyonoyoru") && has_token(r.text, r.text_len, "tokyo"));
    fold_result_free(NULL, &r);

    const char *yoru_kakeru = "\xE5\xA4\x9C\xE3\x81\xAB\xE9\xA7\x86\xE3\x81\x91\xE3\x82\x8B";
    CHECK(token_text(NULL, yoru_kakeru, strlen(yoru_kakeru), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "yoru") && has_token(r.text, r.text_len, "kakeru"));
    CHECK(has_token(r.text, r.text_len, "yorunikakeru"));
    fold_result_free(NULL, &r);

    const char *ikiru = "\xE7\x94\x9F\xE3\x81\x8D\xE3\x82\x8B";
    CHECK(token_text(NULL, ikiru, strlen(ikiru), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "ikiru"));
    fold_result_free(NULL, &r);

    const char *utsukushii = "\xE7\xBE\x8E\xE3\x81\x97\xE3\x81\x84";
    CHECK(token_text(NULL, utsukushii, strlen(utsukushii), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "utsukushii"));
    fold_result_free(NULL, &r);

    const char *hanabana = "\xE8\x8A\xB1\xE3\x80\x85";
    CHECK(token_text(NULL, hanabana, strlen(hanabana), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "hanabana") && has_token(r.text, r.text_len, "huahua"));
    fold_result_free(NULL, &r);

    const char *jihen = "\xE6\x9D\xB1\xE4\xBA\xAC\xE4\xBA\x8B\xE5\xA4\x89";
    CHECK(token_text(NULL, jihen, strlen(jihen), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "toukyoujihen") && has_token(r.text, r.text_len, "tokyojihen"));
    fold_result_free(NULL, &r);

    /* Tied Chinese polyphone FTS: 音樂觀 emits both yinleguan and yinyueguan. */
    const char *yinyueguan = "\xE9\x9F\xB3\xE6\xA8\x82\xE8\xA7\x80";
    CHECK(token_text(NULL, yinyueguan, strlen(yinyueguan), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "yinleguan") && has_token(r.text, r.text_len, "yinyueguan"));
    fold_result_free(NULL, &r);

    /* Thai: สวัสดี emits joined tokens and intact surface clusters. */
    const char *thai = "\xE0\xB8\xAA\xE0\xB8\xA7\xE0\xB8\xB1\xE0\xB8\xAA\xE0\xB8\x94\xE0\xB8\xB5";
    CHECK(token_text(NULL, thai, strlen(thai), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(memchr(r.text, FOLD_SEGMENT_SEPARATOR, r.text_len) == NULL);
    CHECK(has_token(r.text, r.text_len, "sawatdi"));
    CHECK(has_token(r.text, r.text_len, "sawasdee"));
    CHECK(!has_token(r.text, r.text_len, "\xE0\xB8\xB1"));
    fold_result_free(NULL, &r);

    /* Tibetan: བོད་སྐད་ emits tsheg-split syllables and Wylie tokens. */
    const char *tibetan =
        "\xE0\xBD\x96\xE0\xBD\xBC\xE0\xBD\x91\xE0\xBC\x8B\xE0\xBD\xA6\xE0\xBE\x90\xE0\xBD\x91\xE0\xBC\x8B";
    CHECK(token_text(NULL, tibetan, strlen(tibetan), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "bod") && has_token(r.text, r.text_len, "skad"));
    CHECK(has_token(r.text, r.text_len, "bodskad"));
    CHECK(!has_token(r.text, r.text_len, "\xE0\xBC\x8B"));
    fold_result_free(NULL, &r);
}

static void test_tokens_of_latin(void) {
    check_tokens("Hello", FOLD_TOKENS_INDEX, "hello");
    check_tokens("Hello, hello AB12", FOLD_TOKENS_INDEX, "hello hello ab12");
    check_tokens("Hello, hello AB12", FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED, "Hello hello AB12");
    check_tokens("Can't", FOLD_TOKENS_INDEX, "can cant t");
    check_tokens("Can't", FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED, "Can Cant t");
    check_tokens("--", FOLD_TOKENS_INDEX, "");
    fold_result r = {0};

    /* Apostrophe elision: O'Connor, N'Dour, Hawaiʻi. */
    const char *oconnor = "Sin\xC3\xA9"
                          "ad O'Connor";
    CHECK(token_text(NULL, oconnor, strlen(oconnor), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "sinead") && has_token(r.text, r.text_len, "oconnor"));
    fold_result_free(NULL, &r);

    const char *ndour = "Youssou N'Dour";
    CHECK(token_text(NULL, ndour, strlen(ndour), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "youssou") && has_token(r.text, r.text_len, "ndour"));
    fold_result_free(NULL, &r);

    const char *hawaii = "Hawai\xCA\xBBi";
    CHECK(token_text(NULL, hawaii, strlen(hawaii), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "hawaii"));
    fold_result_free(NULL, &r);

    /* Portuguese surface vs folded: país vs pai, recomendação. */
    const char *pais = "pa\xC3\xADs";
    CHECK(token_text(NULL, pais, strlen(pais), FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, pais));
    CHECK(!has_token(r.text, r.text_len, "pai"));
    fold_result_free(NULL, &r);

    const char *rec = "recomenda\xC3\xA7\xC3\xA3o";
    CHECK(token_text(NULL, rec, strlen(rec), FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, rec));
    CHECK(!has_token(r.text, r.text_len, "recomendacao"));
    fold_result_free(NULL, &r);

    CHECK(token_text(NULL, rec, strlen(rec), FOLD_TOKEN_FOLD | FOLD_TOKEN_READING | FOLD_TOKEN_JOINED, NULL, &r) ==
          FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "recomendacao"));
    CHECK(!has_token(r.text, r.text_len, rec));
    fold_result_free(NULL, &r);

    /* Query mode FOLD_TOKEN_CHARACTER | FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED suppresses alternate spellings. */
    const char *muller = "M\xC3\xBCller";
    CHECK(token_text(NULL, muller, strlen(muller), FOLD_TOKENS_INDEX, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "muller") && has_token(r.text, r.text_len, "mueller"));
    fold_result_free(NULL, &r);

    CHECK(token_text(NULL, muller, strlen(muller), FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED, NULL, &r) == FOLD_OK);
    CHECK(has_token(r.text, r.text_len, "muller"));
    CHECK(!has_token(r.text, r.text_len, "mueller") && !has_token(r.text, r.text_len, "miller"));
    fold_result_free(NULL, &r);
}

/* Tokens as "from-to letters", joined by commas. */
static void check_graph(const char *text, uint32_t kinds, const char *expected) {
    fold_token_list list = {0};
    char seen[4096];
    size_t at = 0;
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), kinds, NULL, &list) == FOLD_OK);
    CHECK(list.complete);
    for (size_t i = 0; i < list.count; i++) {
        const fold_token *token = &list.items[i];
        int wrote = snprintf(seen + at, sizeof seen - at, "%s%u-%u %.*s", i > 0 ? "," : "", (unsigned)token->from,
                             (unsigned)token->to, (int)token->text_len, list.text + token->text);
        CHECK(wrote > 0 && (size_t)wrote < sizeof seen - at);
        at += (size_t)wrote;
    }
    seen[at] = '\0';
    CHECK_MSG(strcmp(seen, expected) == 0, seen);
    fold_tokens_free(NULL, &list);
}

/* Words that depend on each other keep places of their own. */
static void test_tokens_line_up(void) {
    const uint32_t readings = FOLD_TOKEN_READING;
    check_graph("rock'n'roll it", FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED, "0-1 rock,0-3 rocknroll,1-2 n,2-3 roll,3-4 it");
    check_graph("\u2154", FOLD_TOKEN_FOLD, "0-1 2,1-2 3");
    check_graph("\u00fc\u0416", readings, "0-1 uzh,0-1 uezh,0-1 izh,0-1 uz,0-1 uez,0-1 iz");
    check_graph("\u30fc", FOLD_TOKEN_FOLD, "");
    check_graph("\uae40\u326e\ub78c", FOLD_TOKEN_SURFACE, "0-1 \uae40,1-2 \u326e,2-3 \ub78c");
    check_graph("\u30fc", FOLD_TOKEN_FOLD | FOLD_TOKEN_SILENT, "0-1 ");
    /* A mark after a separator is a word of its own, as written. */
    check_graph("\u1107\u302a\u0749", FOLD_TOKEN_SURFACE, "0-1 \u1107,1-2 \u0749");
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) == 0u) {
        return;
    }
    /* Two ways to divide the letters: only the first has su, and only the second qiang. */
    check_graph("\u4e00\u5bbf\u5c06", readings,
                "0-5 isshukushou,0-5 isshukusho,0-2 yi,0-1 yi,1-4 xiu,2-3 su,3-5 jiang,4-5 jiang,4-5 qiang");
    /* The suffix r belongs to the whole run, and to each reading of the word before it. */
    check_graph("\u957f\u513f", readings, "0-1 \u957f,0-1 chang,0-1 zhang,0-2 changr,0-2 zhangr,1-2 \u513f,1-2 er");
    /* A reading can begin a word inside a word of the primary fold. */
    check_graph("\u6b69\u3044\u3066\u3044\u308b\u306e", FOLD_TOKEN_FOLD | FOLD_TOKEN_READING,
                "0-1 \u6b65,0-2 aruiteiru,0-1 bu,1-3 iteiruno,2-3 no");
}

/* Every token of a script without spaces says so, however it is spelled, and no other does. */
static void test_unspaced_scripts_are_marked(void) {
    const char *text = "Tokyo \u6771\u4eac \uc11c\uc6b8 \u0416\u0444";
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    for (size_t i = 0; i < list.count; i++) {
        const fold_token *token = &list.items[i];
        bool unspaced = token->begin >= 6 && token->begin < 12;
        CHECK(((token->kind & FOLD_TOKEN_UNSPACED) != 0u) == unspaced);
    }
    fold_tokens_free(NULL, &list);
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX | FOLD_TOKEN_UNSPACED, NULL, &list) ==
          FOLD_INVALID_ARGUMENT);
    /* A character that stands for letters is marked as they are. */
    static const char *const signs[] = {"\u328a", "\u3231", "\u320e", "\u32d0", "\u337b",
                                        "\u6708", "\uac00", "\u3131", "\u3260"};
    for (size_t s = 0; s < sizeof signs / sizeof signs[0]; s++) {
        CHECK(fold_tokens(NULL, NULL, signs[s], strlen(signs[s]), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
        for (size_t i = 0; i < list.count; i++) {
            CHECK_MSG((list.items[i].kind & FOLD_TOKEN_UNSPACED) != 0u, signs[s]);
        }
        fold_tokens_free(NULL, &list);
    }
}

/* A letter that is not heard belongs to the word it is written in, also at its beginning. */
static void test_silent_letters_have_sources(void) {
    static const struct {
        const char *text;
        const char *letters;
        uint32_t begin;
        uint32_t end;
    } expected[] = {
        {"\u0e25\u0e39\u0e01\u0e2b\u0e21\u0e32", "ma", 3, 6},
        {"\u0f51\u0f0b\u0f60\u0f51\u0f74", "du", 2, 5},
        {"\u0f51\u0f0b\u0f60\u0f51\u0f74", "da", 0, 1},
    };
    for (size_t e = 0; e < sizeof expected / sizeof expected[0]; e++) {
        fold_token_list list = {0};
        CHECK(fold_tokens(NULL, NULL, expected[e].text, strlen(expected[e].text), FOLD_TOKENS_INDEX, NULL, &list) ==
              FOLD_OK);
        size_t found = 0;
        for (size_t i = 0; i < list.count; i++) {
            const fold_token *token = &list.items[i];
            if (token->text_len == strlen(expected[e].letters) &&
                memcmp(list.text + token->text, expected[e].letters, token->text_len) == 0) {
                CHECK_MSG(token->begin == expected[e].begin && token->end == expected[e].end, expected[e].letters);
                found++;
            }
        }
        CHECK_MSG(found > 0, expected[e].letters);
        fold_tokens_free(NULL, &list);
    }
}

static void check_name_sources(const char *name, const char *surname, const char *personal, const char *joined,
                               uint32_t split, uint32_t end) {
    /* The surname and personal name cover disjoint spans, and the uninterrupted name covers both. */
    fold_token_list names = {0};
    CHECK(fold_tokens(NULL, NULL, name, strlen(name), FOLD_TOKENS_INDEX, NULL, &names) == FOLD_OK);
    const fold_token *family = NULL;
    const fold_token *given = NULL;
    const fold_token *whole = NULL;
    for (size_t i = 0; i < names.count; ++i) {
        const fold_token *token = &names.items[i];
        const char *letters = names.text + token->text;
        if (token->text_len == strlen(surname) && memcmp(letters, surname, token->text_len) == 0) {
            family = token;
        } else if (token->text_len == strlen(personal) && memcmp(letters, personal, token->text_len) == 0 &&
                   (token->kind & FOLD_TOKEN_READING) != 0u) {
            given = token;
        } else if (token->text_len == strlen(joined) && memcmp(letters, joined, token->text_len) == 0) {
            whole = token;
        }
    }
    CHECK(family != NULL && given != NULL && whole != NULL);
    CHECK(family->begin == 0 && family->end == split && given->begin == split && given->end == end);
    CHECK(family->from == whole->from && family->to == given->from && given->to == whole->to);
    CHECK(whole->begin == 0 && whole->end == end);
    fold_tokens_free(NULL, &names);
}

static void test_name_sources(void) {
    check_name_sources("松井智孝", "matsui", "tomotaka", "matsuitomotaka", 2, 4);
    check_name_sources("早勢美里", "hayase", "misato", "hayasemisato", 2, 4);
    check_name_sources("山崎まさよし", "yamazaki", "masayoshi", "yamazakimasayoshi", 2, 6);
    check_name_sources("山田花子", "yamada", "hanako", "yamadahanako", 2, 4);
    check_name_sources("佐藤健", "satou", "takeru", "satoutakeru", 2, 3);
    check_name_sources("佐々木美咲", "sasaki", "misaki", "sasakimisaki", 3, 5);
}

static void test_tokens_have_sources(void) {
    /* One scalar that normalizes to two, each a token's end and beginning. */
    fold_token_list split = {0};
    CHECK(fold_tokens(NULL, NULL, "\u0958\u0344x", strlen("\u0958\u0344x"), FOLD_TOKENS_INDEX, NULL, &split) ==
          FOLD_OK);
    for (size_t i = 0; i < split.count; i++) {
        CHECK(split.items[i].begin < split.items[i].end && split.items[i].end <= 3);
    }
    fold_tokens_free(NULL, &split);

    /* Decomposed é, an elided apostrophe, and a Thai word whose last letters are silent. */
    const char *text = "Ame\u0301lie, l'e\u0301te\u0301 \u0e17\u0e23\u0e31\u0e21\u0e1b\u0e4c";
    /* A separator that turns into letters. */
    CHECK(fold_tokens(NULL, NULL, "\u00be", strlen("\u00be"), FOLD_TOKENS_INDEX, NULL, &split) == FOLD_OK);
    CHECK(split.count == 2 && split.items[0].begin == 0 && split.items[1].end == 1);
    fold_tokens_free(NULL, &split);

    static const struct {
        const char *letters;
        uint32_t begin;
        uint32_t end;
    } expected[] = {{"amelie", 0, 7}, {"l", 9, 10}, {"lete", 9, 16}, {"ete", 11, 16}, {"tram", 17, 23}};
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    for (size_t e = 0; e < sizeof expected / sizeof expected[0]; e++) {
        size_t i = 0;
        while (i < list.count &&
               (list.items[i].text_len != strlen(expected[e].letters) ||
                memcmp(list.text + list.items[i].text, expected[e].letters, list.items[i].text_len) != 0)) {
            i++;
        }
        CHECK_MSG(i < list.count, expected[e].letters);
        const fold_token *token = &list.items[i];
        CHECK_MSG(token->begin == expected[e].begin && token->end == expected[e].end, expected[e].letters);
        size_t byte = 0;
        uint32_t scalar = 0;
        for (; scalar < token->begin; scalar++) {
            uint32_t cp = 0;
            byte += fold_internal_decode_utf8(text, strlen(text), byte, &cp);
        }
        CHECK(byte == token->byte_begin);
    }
    fold_tokens_free(NULL, &list);
}

enum {
    MAX_WAYS = 4096,
    MAX_LETTERS = 1024,
    MAX_WORDS = 512,
};

typedef struct ways {
    const fold_token_list *list;
    const char *source;
    const fold_token *path[MAX_WORDS];
    size_t joined; /* Stretches of two words or more whose join was found. */
    char letters[MAX_LETTERS];
    char *found[MAX_WAYS];
    size_t count;
} ways;

/* Add a word and a break after it, so that two ways differ if they divide the same letters differently. */
static size_t put_word(char *letters, size_t len, const char *word, size_t word_len) {
    if (word_len > 0) {
        memcpy(letters + len, word, word_len);
        letters[len + word_len] = ' ';
        len += word_len + 1;
    }
    return len;
}

/* The script of a word, where Han and kana count as one. 0 for a script with spaces, which joins across an apostrophe
 * between Latin letters alone. */
static uint32_t joined_script(const ways *w, const fold_token *token) {
    const fold_tables *t = fold_tables_default();
    if ((token->kind & FOLD_TOKEN_UNSPACED) == 0u) {
        return 0;
    }
    for (size_t at = token->byte_begin; at < token->byte_end;) {
        uint32_t cp = 0;
        at += fold_internal_decode_utf8(w->source, token->byte_end, at, &cp);
        fold_script script = fold_family_of(fold_script_of(fold_internal_entry_for(t, cp)));
        if (script != FOLD_SCRIPT_NONE && script != FOLD_SCRIPT_INHERITED) {
            return (uint32_t)(script == FOLD_SCRIPT_KANA ? FOLD_SCRIPT_HAN : script);
        }
    }
    return UINT32_MAX; /* A symbol that stands for several letters. */
}

static bool is_latin_token(const ways *w, const fold_token *token) {
    for (uint32_t i = 0; i < token->text_len; i++) {
        unsigned char c = (unsigned char)w->list->text[token->text + i];
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

/* How many letters of Han or kana a token stands on, without the marks between them. */
static size_t han_letters(const ways *w, uint32_t begin, uint32_t end) {
    size_t letters = 0;
    for (size_t at = begin; at < end;) {
        uint32_t cp = 0;
        at += fold_internal_decode_utf8(w->source, end, at, &cp);
        letters += fold_internal_is_han_or_kana(fold_tables_default(), cp) ? 1u : 0u;
    }
    return letters;
}

/* How many characters two places in the source have between them, without marks that have no sound. */
static size_t sounded(const ways *w, uint32_t begin, uint32_t end) {
    const fold_tables *t = fold_tables_default();
    size_t count = 0;
    for (size_t at = begin; at < end;) {
        uint32_t cp = 0;
        at += fold_internal_decode_utf8(w->source, end, at, &cp);
        count += fold_kind_of(fold_internal_entry_for(t, cp)) == FOLD_KIND_DROP &&
                         fold_internal_cluster_ext(t, cp) == FOLD_CEXT_EXTEND
                     ? 0u
                     : 1u;
    }
    return count;
}

/* A token from the first word to the last that a way in these styles can take, spelled like this unless letters is
 * NULL. */
static bool has_whole(const ways *w, const fold_token *first, const fold_token *last, const char *letters, size_t len,
                      const fold_style_set *styles) {
    for (size_t i = 0; i < w->list->count; i++) {
        const fold_token *token = &w->list->items[i];
        if (token->from == first->from && token->to == last->to && token->begin == first->begin &&
            token->end == last->end &&
            (letters == NULL || (token->text_len == len && memcmp(w->list->text + token->text, letters, len) == 0)) &&
            fold_styles_agree(fold_styles_intersect(*styles, fold_token_styles(w->list, token)))) {
            return true;
        }
    }
    return false;
}

/* A longer Japanese stretch is one word in one reading of each style, unless a mark divides it. */
static void check_long_stretch(const ways *w, const fold_token *first, const fold_token *last,
                               const fold_style_set *styles) {
    if (last->end - first->begin > FOLD_MAX_JOINED_RUN ||
        han_letters(w, first->byte_begin, last->byte_end) != last->end - first->begin) {
        return;
    }
    for (unsigned style = 1; style < FOLD_HAN_PINYIN_STYLE; style++) {
        fold_edge_styles japanese;
        memset(&japanese, 0xFF, sizeof japanese);
        fold_internal_limit_style(&japanese, FOLD_SCRIPT_HAN, style);
        fold_style_set both = *styles;
        for (size_t i = 0; i < FOLD_STYLE_WORDS; i++) {
            both.bits[i] &= japanese.bits[i];
        }
        CHECK_MSG(!fold_styles_agree(both) || has_whole(w, first, last, NULL, 0, &both), w->source);
    }
}

/* The words from first up to end stand without a written break, so the reading that takes them has them as one word
 * too, with the same places at both ends. */
static void check_stretch(ways *w, size_t first, size_t end, const fold_style_set *styles) {
    char letters[MAX_LETTERS];
    size_t len = 0;
    size_t words = 0;
    const fold_token *begin = w->path[first];
    const fold_token *last = w->path[end - 1];
    uint32_t script = joined_script(w, begin);
    uint32_t limit = script == (uint32_t)FOLD_SCRIPT_HAN ? FOLD_MAX_JOINED_CHOICES : FOLD_MAX_JOINED_RUN;
    for (size_t i = first; i < end; i++) {
        /* Characters kept as they are written are searched one by one. */
        if (!is_latin_token(w, w->path[i])) {
            return;
        }
        memcpy(letters + len, w->list->text + w->path[i]->text, w->path[i]->text_len);
        len += w->path[i]->text_len;
        words += w->path[i]->text_len > 0 ? 1u : 0u;
    }
    if (words < 2) {
        return;
    }
    if (script != 0 && (script == (uint32_t)FOLD_SCRIPT_HAN ? sounded(w, begin->byte_begin, last->byte_end)
                                                            : last->end - begin->begin) > limit) {
        if (script == (uint32_t)FOLD_SCRIPT_HAN) {
            check_long_stretch(w, begin, last, styles);
        }
        return;
    }
    letters[len] = '\0';
    if (has_whole(w, begin, last, letters, len, styles)) {
        w->joined++;
        return;
    }
    CHECK_MSG(false, w->source);
}

/* A character without a reading, which is searched by itself. */
static bool is_kept(const ways *w, const fold_token *token) {
    return (token->kind & FOLD_TOKEN_UNSPACED) != 0u && !is_latin_token(w, token);
}

static void check_stretches(ways *w, size_t words, const fold_style_set *styles) {
    size_t first = 0;
    for (size_t i = 1; i <= words; i++) {
        if (i == words || (w->path[i]->kind & FOLD_TOKEN_BREAK) != 0u || is_kept(w, w->path[i]) ||
            is_kept(w, w->path[i - 1]) || joined_script(w, w->path[i]) != joined_script(w, w->path[i - 1]) ||
            (joined_script(w, w->path[i]) == 0 && w->path[i]->begin == w->path[i - 1]->end)) {
            check_stretch(w, first, i, styles);
            first = i;
        }
    }
}

/* Whether words that agree with each other and with a joined token spell the rest of it. */
static bool spells_join(const fold_token_list *list, const fold_token *joined, uint32_t from, size_t len,
                        const fold_style_set *styles) {
    if (from == joined->to) {
        return len == joined->text_len;
    }
    for (size_t i = 0; i < list->count; i++) {
        const fold_token *token = &list->items[i];
        if (token->from != from || token->to > joined->to || (token->kind & FOLD_TOKEN_JOINED) != 0u ||
            token->text_len > joined->text_len - len || (from == joined->from && token->begin != joined->begin) ||
            (token->to == joined->to && token->end != joined->end) ||
            memcmp(list->text + token->text, list->text + joined->text + len, token->text_len) != 0) {
            continue;
        }
        fold_style_set both = fold_styles_intersect(*styles, fold_token_styles(list, token));
        if (fold_styles_agree(both) && spells_join(list, joined, token->to, len + token->text_len, &both)) {
            return true;
        }
    }
    return false;
}

/* Collect the words of every coherent way through the graph. */
static void follow(ways *w, uint32_t from, size_t words, size_t len, const fold_style_set *styles) {
    if (from == w->list->last) {
        if (words > 0) {
            check_stretches(w, words, styles);
        }
        CHECK(w->count < MAX_WAYS);
        w->found[w->count] = malloc(len + 1);
        CHECK(w->found[w->count] != NULL);
        memcpy(w->found[w->count], w->letters, len);
        w->found[w->count++][len] = '\0';
        return;
    }
    for (size_t i = 0; i < w->list->count; i++) {
        const fold_token *token = &w->list->items[i];
        if (token->from != from || (token->kind & FOLD_TOKEN_JOINED) != 0u) {
            continue;
        }
        fold_style_set both = fold_token_styles(w->list, token);
        if (styles != NULL) {
            both = fold_styles_intersect(*styles, both);
        }
        if (fold_styles_agree(both)) {
            CHECK(len + token->text_len + 1 < MAX_LETTERS && words < MAX_WORDS);
            w->path[words] = token;
            follow(w, token->to, words + 1, put_word(w->letters, len, w->list->text + token->text, token->text_len),
                   &both);
        }
    }
}

static bool has_way(const ways *w, const char *letters) {
    size_t i = 0;
    while (i < w->count && strcmp(w->found[i], letters) != 0) {
        i++;
    }
    return i < w->count;
}

/* The coherent ways through a text are its readings, no more and no fewer, and so are its joined words. Returns how
 * many stretches of the ways were found as one word. */
static size_t check_selected_ways(const char *text, const fold_options *options) {
    const fold_tables *t = fold_tables_default();
    fold_allocator alloc;
    CHECK(fold_internal_resolve_alloc(NULL, &alloc) == FOLD_OK);
    fold_decoded in = {0};
    CHECK(fold_internal_decode(t, &alloc, text, strlen(text), true, &in) == FOLD_OK);
    fold_selection selection;
    fold_internal_select(t, options, &selection);
    fold_all_result all = {0};
    CHECK(fold_internal_all_folds_utf32(t, &alloc, in.cps, in.len, NULL, false, true, &selection, &all, NULL) ==
          FOLD_OK);
    fold_internal_decoded_free(&alloc, &in);
    fold_token_list list = {0};
    uint32_t kinds = FOLD_TOKEN_FOLD | FOLD_TOKEN_READING | FOLD_TOKEN_JOINED | FOLD_TOKEN_SILENT;
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), kinds, options, &list) == FOLD_OK);
    size_t joined = 0;
    fold_convention_set pinyin = {0};
    CHECK(fold_conventions_find(NULL, "chinese-pinyin", 14, &pinyin) == FOLD_OK);
    if (all.complete && list.complete) {
        ways *w = calloc(1, sizeof *w);
        ways *readings = calloc(1, sizeof *readings);
        CHECK(w != NULL && readings != NULL);
        w->list = &list;
        w->source = text;
        follow(w, 0, 0, 0, NULL);
        for (size_t i = 0; i < list.count; i++) {
            const fold_token *token = &list.items[i];
            fold_style_set styles = fold_token_styles(&list, token);
            CHECK_MSG((token->kind & FOLD_TOKEN_JOINED) == 0u || spells_join(&list, token, token->from, 0, &styles),
                      text);
            fold_convention_set used = fold_token_conventions(&list, token);
            CHECK_MSG((token->kind & FOLD_TOKEN_JOINED) == 0u || memcmp(&used, &pinyin, sizeof used) != 0 ||
                          han_letters(w, token->byte_begin, token->byte_end) <= FOLD_MAX_JOINED_CHOICES,
                      text);
        }
        for (size_t i = 0; i < all.count; i++) {
            fold_text_scan scan = {.text = all.items[i].text, .len = all.items[i].text_len};
            fold_text_word word;
            char *letters = calloc(2, scan.len + 1); /* Unspaced words need room for their breaks. */
            CHECK(letters != NULL);
            for (size_t len = 0; fold_internal_next_word(t, &scan, &word);) {
                len = put_word(letters, len, scan.text + word.begin, word.end - word.begin);
            }
            CHECK_MSG(has_way(w, letters), text);
            readings->found[readings->count++] = letters;
        }
        for (size_t i = 0; i < w->count; i++) {
            CHECK_MSG(has_way(readings, w->found[i]), text);
            free(w->found[i]);
        }
        for (size_t i = 0; i < readings->count; i++) {
            free(readings->found[i]);
        }
        free(readings);
        joined = w->joined;
        free(w);
    }
    CHECK(list.text[list.text_len] == '\0');
    for (size_t i = 0; i < list.count; i++) {
        const fold_token *token = &list.items[i];
        CHECK_MSG(i == 0 || token->from != token[-1].from || ((token->kind ^ token[-1].kind) & FOLD_TOKEN_BREAK) == 0u,
                  text);
        CHECK(token->styles <= list.style_count);
        CHECK(fold_styles_agree(fold_token_styles(&list, token)));
        CHECK(token->from < token->to && token->to <= list.last && token->begin < token->end);
        CHECK(token->byte_begin < token->byte_end && token->byte_end <= strlen(text));
        CHECK(i == 0 || token->from >= token[-1].from);
        CHECK((token->text_len == 0) == ((token->kind & FOLD_TOKEN_SILENT) != 0u));
    }
    fold_tokens_free(NULL, &list);
    fold_all_free(&alloc, &all);
    return joined;
}

static void check_ways_are_readings(const char *text) {
    (void)check_selected_ways(text, NULL);
}

/* The bytes of the first token spelled like this, and whether a break stands before it. name chooses one convention, or
 * is NULL for the defaults. */
static void check_selected_place(const char *text, const char *name, const char *letters, uint32_t begin, uint32_t end,
                                 bool has_break) {
    fold_convention_set set = {0};
    CHECK(name == NULL || fold_conventions_find(NULL, name, strlen(name), &set) == FOLD_OK);
    const fold_options options = {.conventions = name == NULL ? NULL : &set};
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX | FOLD_TOKEN_SOUND, &options, &list) ==
          FOLD_OK);
    size_t i = 0;
    while (i < list.count && (list.items[i].text_len != strlen(letters) ||
                              memcmp(list.text + list.items[i].text, letters, strlen(letters)) != 0)) {
        i++;
    }
    CHECK_MSG(i < list.count, letters);
    CHECK_MSG(list.items[i].byte_begin == begin && list.items[i].byte_end == end, letters);
    CHECK_MSG(((list.items[i].kind & FOLD_TOKEN_BREAK) != 0u) == has_break, letters);
    fold_tokens_free(NULL, &list);
}

static void check_place(const char *text, const char *letters, uint32_t begin, uint32_t end, bool has_break) {
    check_selected_place(text, NULL, letters, begin, end, has_break);
}

/* A token spelled like this credits one convention alone. */
static void check_credit(const char *text, const char *letters, const char *name) {
    fold_convention_set expected = {0};
    CHECK(fold_conventions_find(NULL, name, strlen(name), &expected) == FOLD_OK);
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    size_t found = 0;
    for (size_t i = 0; i < list.count; i++) {
        const fold_token *token = &list.items[i];
        if (token->text_len == strlen(letters) && memcmp(list.text + token->text, letters, token->text_len) == 0) {
            fold_convention_set used = fold_token_conventions(&list, token);
            CHECK_MSG(memcmp(&used, &expected, sizeof used) == 0, letters);
            found++;
        }
    }
    CHECK_MSG(found > 0, letters);
    fold_tokens_free(NULL, &list);
}

/* Whether a list has a token of the same letters in the same place. */
static bool has_same_token(const fold_token_list *list, const char *text, const fold_token *token) {
    for (size_t i = 0; i < list->count; i++) {
        const fold_token *other = &list->items[i];
        if (other->byte_begin == token->byte_begin && other->byte_end == token->byte_end &&
            other->text_len == token->text_len &&
            memcmp(list->text + other->text, text + token->text, token->text_len) == 0) {
            return true;
        }
    }
    return false;
}

/* Each convention that a joined word credits spells it alone. A listed local name can stand among words of another. */
static void check_join_credits(const char *text) {
    fold_convention_set local = {0};
    CHECK(fold_conventions_find(NULL, "chinese-local-names", 19, &local) == FOLD_OK);
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    for (uint32_t id = 0; id < FOLD_MAX_CONVENTIONS; id++) {
        fold_convention_set alone = {0};
        fold_conventions_add(&alone, id);
        const fold_options options = {.conventions = &alone};
        fold_token_list single = {0};
        for (size_t i = 0; i < list.count; i++) {
            const fold_token *token = &list.items[i];
            fold_convention_set used = fold_token_conventions(&list, token);
            if ((token->kind & FOLD_TOKEN_JOINED) == 0u || !fold_conventions_has(&used, id) ||
                !fold_conventions_is_empty(&(fold_convention_set){{used.bits[0] & local.bits[0]}})) {
                continue;
            }
            CHECK(single.count > 0 ||
                  fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX, &options, &single) == FOLD_OK);
            CHECK_MSG(has_same_token(&single, list.text, token), text);
        }
        fold_tokens_free(NULL, &single);
    }
    fold_tokens_free(NULL, &list);
}

/* Chinese leaves kana as the primary fold does, so a Han convention has no part in it on either side. */
static void test_kana_credits(void) {
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) == 0u) {
        return;
    }
    static const char *const texts[] = {"\u53f0\u5317\u3068", "\u3068\u53f0\u5317"}; /* 台北と, と台北 */
    static const char *const names[] = {"chinese-local-names", "yue", "chinese-pinyin"};
    for (size_t i = 0; i < 6; i++) {
        fold_convention_set set = {0};
        CHECK(fold_conventions_find(NULL, names[i / 2], strlen(names[i / 2]), &set) == FOLD_OK);
        const fold_options options = {.conventions = &set};
        fold_token_list list = {0};
        CHECK(fold_tokens(NULL, NULL, texts[i % 2], 9, FOLD_TOKENS_INDEX | FOLD_TOKEN_SOUND, &options, &list) ==
              FOLD_OK);
        size_t kana = 0;
        for (size_t k = 0; k < list.count; k++) {
            const fold_token *token = &list.items[k];
            fold_convention_set used = fold_token_conventions(&list, token);
            const char *letters = list.text + token->text;
            if (token->end == token->begin + 1u && ((token->text_len == 2 && memcmp(letters, "to", 2) == 0) ||
                                                    (token->text_len == 3 && memcmp(letters, "~TU", 3) == 0))) {
                CHECK_MSG(fold_conventions_is_empty(&used), names[i / 2]);
                kana++;
            } else if (letters[0] != '~' && (unsigned char)letters[0] < 0x80u) {
                CHECK_MSG(!fold_conventions_is_empty(&used), names[i / 2]);
            }
        }
        CHECK(kana >= 2);
        fold_tokens_free(NULL, &list);
    }
}

/* Each reading of a short stretch is one word as well, whichever choices it takes. */
static void test_joined_readings(void) {
    fold_convention_set all = fold_conventions_all();
    fold_options options = {.conventions = &all};
    static const char *const texts[] = {
        "\u5c71\u4e0a\u306e\u6b4c", /* 山上の歌 */
        "\u5915\u65e5 \u5c71\u4e0a\u306e\u6b4c",
        "\u591c\u306b\u99c6\u3051\u308b", /* 夜に駆ける */
        "\u771f\u3063\u6697", /* 真っ暗, where Chinese has no sound for the kana */
        "\u53f0\u5317\u306e\u591c", /* 台北の夜 */
        "\u540e\u6765\u7684\u6211\u4eec", /* 后来的我们 */
        "\u6f22\U000e0100\u5b57\u306e\u6b4c", /* A variant selector ends no word. */
        "\u6771\u4eac\U000e0100\u306e\u6b4c", /* 東京の歌 */
        "\u6f22\U000e0100\u304d\u3083", /* 漢きゃ, where the kana is read alike in every style */
        "\u738b\U000e0100\u3055\u3093", /* 王さん */
        "\u6b4c \u337b", /* A space before a character that stands for two is not between them. */
        "\u0e44\u0e1b\u0e40\u0e1e\u0e0a\u0e23\u0e1a\u0e38\u0e23\u0e35", /* ไปเพชรบุรี */
        "\u0e44\u0e1b\u0e40\u0e1e\u0e0a\u0e23\u0e1a\u0e38\u0e23\u0e35 \u0e46",
        "\u0e44\u0e1b\u0e40\u0e1e\u0e0a\u0e23\u0e1a\u0e38\u0e23\u0e35\u0e46",
        "\u0e44\u0e1b\u0e40\u0e1e\u0e0a\u0e23\u0e1a\u0e38\u0e23\u0e35 \u0e46\u0e23\u0e2d", /* ไปเพชรบุรี ๆรอ */
        "\u0e17\u0e35\u0e48\u0e41\u0e1f\u0e19 \u0e46 \u0e23\u0e2d", /* ที่แฟน ๆ รอ */
        "\u0ea5\u0eb2\u0ea7\u0ea7\u0ebd\u0e87\u0e88\u0eb1\u0e99 \u0ec6",
        "\u0ea7\u0ebd\u0e87\u0e88\u0eb1\u0e99", /* ວຽງຈັນ */
        "\u0f56\u0f7c\u0f51\u0f0b\u0f61\u0f72\u0f42", /* བོད་ཡིག */
        "O'M\u00fcller",
        "rock'n'r\u00f6ll",
    };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        bool han = (unsigned char)texts[i][0] >= 0xE3u && (unsigned char)texts[i][0] <= 0xE9u;
        size_t least = !han || (fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) != 0u ? 1u : 0u;
        CHECK_MSG(check_selected_ways(texts[i], NULL) >= least, texts[i]);
        CHECK_MSG(check_selected_ways(texts[i], &options) >= least, texts[i]);
        check_join_credits(texts[i]);
    }
    check_place("\u0e44\u0e1b\u0e40\u0e1e\u0e0a\u0e23\u0e1a\u0e38\u0e23\u0e35 \u0e46", "paiphetburee", 0, 30, false);
    check_place("O'M\u00fcller", "omueller", 0, 9, false);
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) != 0u) {
        check_place("\u5c71\u4e0a\u306e\u6b4c", "sanjonouta", 0, 12, false);
        check_place("\u5c71\u4e0a\u306e\u6b4c", "sanjounouta", 0, 12, false);
        check_place("\u5c71\u4e0a\u306e\u6b4c", "yamauenouta", 0, 12, false);
        check_place("\u5c71\u4e0a\u306e\u6b4c", "yamakaminouta", 0, 12, false);
        /* A joined word credits its own reading, not every reading that shares one of its words. */
        check_credit("\u5c71\u4e0a\u306e\u6b4c", "sanjonouta", "japanese-hepburn");
        check_credit("\u5c71\u4e0a\u306e\u6b4c", "sanjounouta", "japanese-wapuro");
        check_place("\u6f22\U000e0100\u5b57", "kanji", 0, 10, false);
        /* 王東京さくら, where the part after the mark is joined on its own too. */
        check_selected_place("\u738b\U000e0100\u6771\u4eac\u3055\u304f\u3089", "chinese-pinyin", "dongjingsakura", 7,
                             22, false);
    }
}

/* A stretch is joined in its own reading, whatever else is selected. */
static void test_selected_joins(void) {
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) == 0u) {
        return;
    }
    static const struct {
        const char *text;
        const char *name;
    } cases[] = {
        {"\u738b\U000e0100\u3055\u3093", "chinese-pinyin"}, /* 王さん */
        {"\u738b\u83f2\u3063\u3066", "ja"}, /* 王菲って, where 菲 has no Japanese reading */
        {"\u738b\u83f2\u3063\u3066\u8a00\u3046", "ja"}, /* 王菲って言う */
        {"\u5fc3\u306e\u738b\u83f2\u3063\u3066\u8a00\u3046\u591c\u306e\u6b4c", "ja"}, /* 心の王菲って言う夜の歌 */
        {"\u6771\u4eac\u306e\u6b4c\u6771\u4eac\u306e\u6b4c\u6771\u4eac", "ja"}, /* 東京の歌東京の歌東京 */
        /* A character without a reading ends a stretch, and the limits hold for each one. */
        {"\u3055\u304f\u3089\u3053\u83f2\u5c71\u4e0a\u306e\u6b4c", "ja"}, /* さくらこ菲山上の歌 */
        {"\u53f0\u5317\u738b\u53f0\u5357", "hokkien-places"}, /* 台北王台南 */
        /* ページ書き込み保護, where 込 has no pinyin */
        {"\u30da\u30fc\u30b8\u66f8\u304d\u8fbc\u307f\u4fdd\u8b77", "chinese-pinyin"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        fold_convention_set set = {0};
        CHECK(fold_conventions_find(NULL, cases[i].name, strlen(cases[i].name), &set) == FOLD_OK);
        const fold_options options = {.conventions = &set};
        (void)check_selected_ways(cases[i].text, &options);
        check_join_credits(cases[i].text);
    }
    check_selected_place(cases[5].text, "ja", "sanjonouta", 15, 27, false);
    check_selected_place(cases[5].text, "ja", "yamauenouta", 15, 27, false);
    check_selected_place(cases[6].text, "hokkien-places", "taipak", 0, 6, false);
    check_selected_place(cases[6].text, "hokkien-places", "tailam", 9, 15, false);
    check_selected_place(cases[7].text, "chinese-pinyin", "mibaohu", 18, 27, false);
    /* 你好你好你好你好 with a mark, which is no letter of the eight. */
    check_selected_place("\u4f60\U000e0100\u597d\u4f60\u597d\u4f60\u597d\u4f60\u597d", "chinese-pinyin",
                         "nihaonihaonihaonihao", 0, 28, false);
}

/* The primary fold of one word that a mark divides is joined as the primary fold, also where Chinese is read, which has
 * no reading of kana. */
static void test_primary_join(void) {
    static const char text[] = "\u3042\ufe00\u3044"; /* あい */
    fold_convention_set sets[2] = {0};
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) != 0u) {
        CHECK(fold_conventions_find(NULL, "chinese-pinyin", 14, &sets[1]) == FOLD_OK);
    }
    static const uint32_t kinds[] = {FOLD_TOKENS_INDEX, FOLD_TOKEN_FOLD | FOLD_TOKEN_JOINED};
    for (size_t k = 0; k < 4; k++) {
        const fold_options options = {.conventions = &sets[k / 2]};
        fold_token_list list = {0};
        CHECK(fold_tokens(NULL, NULL, text, sizeof text - 1, kinds[k % 2], &options, &list) == FOLD_OK);
        size_t found = 0;
        for (size_t i = 0; i < list.count; i++) {
            const fold_token *token = &list.items[i];
            if ((token->kind & FOLD_TOKEN_JOINED) != 0u) {
                CHECK(token->text_len == 2 && memcmp(list.text + token->text, "ai", 2) == 0);
                CHECK((token->kind & FOLD_TOKEN_FOLD) != 0u && (token->kind & FOLD_TOKEN_READING) == 0u);
                found++;
            }
        }
        CHECK(found == 1);
        fold_tokens_free(NULL, &list);
    }
}

/* The limit holds for each side of a written space on its own. */
static void test_long_joins(void) {
    static const char *const words[][2] = {
        {"\u0e44\u0e1b", " \u0e46"}, /* ไป and its repetition */
        {"\u0ec4\u0e9b", " \u0ec6"}, /* ໄປ */
    };
    for (size_t k = 0; k < 2; k++) {
        char text[256] = "";
        for (size_t i = 0; i < FOLD_MAX_JOINED_RUN / 2; i++) {
            strcat(text, words[k][0]);
        }
        CHECK_MSG(check_selected_ways(text, NULL) > 0, text);
        strcat(text, words[k][1]);
        CHECK_MSG(check_selected_ways(text, NULL) > 0, text);
        strcat(text, words[k][0]);
        CHECK_MSG(check_selected_ways(text, NULL) > 1, text);
    }
    /* 香港 你好你好你好你好你, where a local name beside a run leaves it the limit of pinyin. */
    (void)check_selected_ways("\u9999\u6e2f \u4f60\u597d\u4f60\u597d\u4f60\u597d\u4f60\u597d\u4f60", NULL);
}

static void test_han_spellings(void) {
    fold_convention_set all = fold_conventions_all();
    fold_options options = {.conventions = &all};
    (void)check_selected_ways("新竹 高雄", &options);
    (void)check_selected_ways("黎明之前 王家衛", &options);
    (void)check_selected_ways("香港/台北市 新竹站", &options);
    (void)check_selected_ways("新竹縣 臺南安平", &options);
    (void)check_selected_ways("台北市/高雄市", &options);
    (void)check_selected_ways("香港九龍 張國榮", &options);
    (void)check_selected_ways("海闊天空/樂隊", &options);
    (void)check_selected_ways("銀行 音乐", &options);
    (void)check_selected_ways("音樂/垃圾", &options);
    (void)check_selected_ways("蕭と蔡", &options);
    (void)check_selected_ways("Müller 重慶", &options);
    (void)check_selected_ways("蕭/東京/新竹", &options);
}

static void test_ways_are_readings(void) {
    fold_convention_set all = fold_conventions_all();
    fold_options options = {.conventions = &all};
    (void)check_selected_ways("Nguyễn Thị Hồng", &options);
    (void)check_selected_ways("Běijīng Shànghǎi", &options);
    (void)check_selected_ways("Müller Ørsted Ĉiu ĵaŭdo Đorđe", &options);
    fold_convention_set extended = fold_conventions_default(NULL);
    fold_conventions_add(&extended, FOLD_ID_INDIC_SCHOLARLY);
    (void)check_selected_ways("शिव প্রদীপ పంచతంత్రం", &(fold_options){.conventions = &extended});
    fold_convention_set longer = {0};
    fold_conventions_add(&longer, FOLD_ID_INDIC_LONG);
    (void)check_selected_ways("প্রদীপ မြန်မာ ភ្នំពេញ காதல்", &(fold_options){.conventions = &longer});
    /* The same optional final vowel at the stack limit and on the general path. */
    char indic[3 * 65 + 1];
    for (size_t k = 0; k < 65; k++) {
        memcpy(indic + k * 3, "श", 3);
    }
    indic[3 * 65] = 0;
    check_ways_are_readings(indic);
    indic[3 * 64] = 0;
    check_ways_are_readings(indic);
    check_ways_are_readings("शिवabcপ্রদীপ");
    check_ways_are_readings("ត្បូងឃ្មុំ သင်္ကြန် तिरु");
    check_ways_are_readings("प्रदीप சூர்யா");

    FILE *cases = fopen(FOLD_CASES_PATH, "rb");
    CHECK(cases != NULL);
    char line[4096];
    while (fgets(line, sizeof line, cases) != NULL) {
        line[strcspn(line, "\t\r\n")] = '\0';
        if (line[0] != '#' && line[0] != '\0') {
            check_ways_are_readings(line);
        }
    }
    fclose(cases);
    /* Reuse is valid only for the same scalars. Iteration, variant forms and simplified keys can differ. */
    check_ways_are_readings("\u677e\u4e95\u667a\u5b5d \u5317\u4eac\u5927\u5b66 \u677e\u4e95\u667a\u5b5d");
    check_ways_are_readings("\u6771\u4eac \u9ad9\u6a4b \u6771\u4eac");
    check_ways_are_readings("\u5c71\u4e0a\u306e\u6b4c \u5c71\u4e0a");
    check_ways_are_readings("\u53f0\u6e7e \u81fa\u7063 \u53f0\u6e7e");
    check_ways_are_readings("\u4eba\u4eba \u4eba\u3005 \u4eba\u4eba");
    check_ways_are_readings("\u4e00\u4eba \u4e8c\u4eba \u4e00\u4eba");
    /* An unspaced character divides the words around it even if it is not heard or stands for several, and the suffix
     * r can be all that tells two ways to divide a text apart. */
    static const char *const divided[] = {
        "A\u30fcB",           "\u3063b",      "\u3300a",     "\u3314A", "\u65e5\177\u00e4", "a\u0ec6b",
        "\u957f\u5973\u513f", "\u30fc\u0301", "\u3063\u200d"};
    for (size_t i = 0; i < sizeof divided / sizeof divided[0]; i++) {
        check_ways_are_readings(divided[i]);
    }
}

/* Every separator divides words alike, whatever script it comes from. */
static void test_written_breaks(void) {
    static const char *const separators[] = {" ", ", ", "\u00a0", "\u3000", "\u3001", "\u30fb", "\u060c", "\u2014"};
    for (size_t i = 0; i < sizeof separators / sizeof separators[0]; i++) {
        char text[64];
        uint32_t gap = (uint32_t)strlen(separators[i]);
        (void)snprintf(text, sizeof text, "hello%sworld%s", separators[i], separators[i]);
        check_place(text, "hello", 0, 5, false);
        check_place(text, "world", 5 + gap, 10 + gap, true);
        fold_token_list list = {0};
        CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX | FOLD_TOKEN_SILENT, NULL, &list) ==
              FOLD_OK);
        CHECK_MSG(list.count == 2 && list.ends_in_break, text);
        fold_tokens_free(NULL, &list);
    }
    check_place("can't stop", "t", 4, 5, false);
    check_place("can't stop", "cant", 0, 5, false);
    check_place("\u00bd", "2", 0, 2, true);
    check_place("A\u30fcB", "b", 4, 5, false);
    /* The space before a repetition sign is written, although the sign repeats the word before it. */
    check_place("\u0e01 \u0e46", "\u0e46", 4, 7, true);
    check_place("\u0ea5\u0eb2\u0ea7 \u0ec6", "\u0ec6", 10, 13, true);
    check_place("\u0e01\u0e46", "\u0e46", 3, 6, false);
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, "world'", 6, FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK && !list.ends_in_break);
    fold_tokens_free(NULL, &list);
    /* An apostrophe with no word before it is no word either, whichever way the text is read. */
    static const char *const alone[] = {"tok '", "tok \u2019", "tok ''"};
    static const uint32_t kinds[] = {FOLD_TOKEN_FOLD, FOLD_TOKEN_SURFACE, FOLD_TOKENS_INDEX,
                                     FOLD_TOKENS_INDEX | FOLD_TOKEN_SURFACE};
    for (size_t i = 0; i < 12; i++) {
        const char *text = alone[i % 3];
        CHECK(fold_tokens(NULL, NULL, text, strlen(text), kinds[i / 3] | FOLD_TOKEN_SILENT, NULL, &list) == FOLD_OK);
        CHECK_MSG(list.last == 1 && list.count == 1 && list.ends_in_break, text);
        fold_tokens_free(NULL, &list);
    }
    /* A separator that is no space does not make one word of a whole line, which would have too many spellings. */
    const char *names = "M\u00fcller\u00a0\u0391\u03b8\u03ae\u03bd\u03b1\u00a0"
                        "\u041c\u043e\u0441\u043a\u0432\u0430\u00a0\u0535\u0580\u0587\u0561\u0576\u00a0"
                        "\u05e9\u05dc\u05d5\u05dd\u00a0\u0645\u062d\u0645\u062f";
    CHECK(fold_tokens(NULL, NULL, names, strlen(names), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK && list.complete);
    fold_tokens_free(NULL, &list);
}

/* The Arabic article is divided from its word in one convention. Nobody wrote a break there. */
static void test_article_sources(void) {
    static const char name[] = "arabic-catalogue";
    static const struct {
        const char *text;
        const char *word;
        const char *key;
        uint32_t begin;
        uint32_t end;
        bool has_break;
    } expected[] = {
        {"\u0627\u0644\u0643\u062a\u0627\u0628", "kitab", "~KTB", 4, 12, false}, /* الكتاب */
        {"\u0627\u0644 \u0643\u062a\u0627\u0628", "kitab", "~KTB", 5, 13, true},
        {"\u0627\u0644\u0634\u0645\u0633", "sams", "~SMS", 4, 10, false}, /* الشمس */
        {"\u0627\u0644 \u0634\u0645\u0633", "sams", "~SMS", 5, 11, true},
    };
    for (size_t i = 0; i < sizeof expected / sizeof expected[0]; i++) {
        check_selected_place(expected[i].text, name, "al", 0, 4, false);
        check_selected_place(expected[i].text, name, "~AL", 0, 4, false);
        check_selected_place(expected[i].text, name, expected[i].word, expected[i].begin, expected[i].end,
                             expected[i].has_break);
        check_selected_place(expected[i].text, name, expected[i].key, expected[i].begin, expected[i].end,
                             expected[i].has_break);
    }
    /* Vowel marks stay with the letter before them: الْكِتَاب and اَلْكِتَاب. */
    check_selected_place("\u0627\u0644\u0652\u0643\u0650\u062a\u064e\u0627\u0628", name, "al", 0, 6, false);
    check_selected_place("\u0627\u0644\u0652\u0643\u0650\u062a\u064e\u0627\u0628", name, "kitab", 6, 18, false);
    check_selected_place("\u0627\u064e\u0644\u0652\u0643\u0650\u062a\u064e\u0627\u0628", name, "al", 0, 8, false);
    check_selected_place("\u0627\u064e\u0644\u0652\u0643\u0650\u062a\u064e\u0627\u0628", name, "~KTB", 8, 20, false);
    check_selected_place("\u0627\u0644\u0641", name, "alf", 0, 6, false); /* الف has no article. */
}

/* A mark lies in the word it is written on, and a separator before a mark in none. */
static void test_marks_have_sources(void) {
    /* The middle character is composed of two marks. Neither is a part of the kana before it. */
    const char *kana = "\u304b\u0344\u304d";
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, kana, strlen(kana), FOLD_TOKENS_INDEX | FOLD_TOKEN_SILENT, NULL, &list) == FOLD_OK);
    for (size_t i = 0; i < list.count; i++) {
        bool is_silent = (list.items[i].kind & FOLD_TOKEN_SILENT) != 0u;
        CHECK(!is_silent || (list.items[i].begin == 1 && list.items[i].end == 2));
    }
    fold_tokens_free(NULL, &list);
    check_place("A \u0301\u0327b", "b", 2, 7, true);
    /* A typed geresh belongs to the word when it changes the letter before it, and a closing quote does not. */
    check_place("\u05d2'", "j", 0, 3, false);
    check_place("\u05d2'\u05d5\u05e8\u05d2'", "jorj", 0, 10, false);
    check_place("'\u05d2'", "g", 1, 3, false);
    check_place("'\u05e8\u05d5\u05ea'", "ruth", 1, 7, false);
    check_place("'1\u05d2'", "1j", 1, 5, false);
    check_place("a'\u0301\u05d2'", "j", 4, 7, false);
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) != 0u) {
        check_place("\u6f22\U000e0100\u5b57", "han", 0, 7, false);
        check_place("\u6f22\U000e0100\u5b57", "zi", 7, 10, false);
        /* The words on each side of an apostrophe can be typed as if they were ones of their own. */
        check_place("\u0f62\u0f44\u0f0b\u0f56\u0f60\u0f72", "rangba", 0, 12, false);
        check_place("\u0f62\u0f44\u0f0b\u0f56\u0f60\u0f72\u0f0b\u0f61\u0f72", "iyi", 12, 27, false);
        check_place("\u0f56\u0f7c\u0f51\u0f0b\u0f66\u0f90\u0f51\u0f0b\u0f60\u0f51\u0f72\u0f0b\u0f53\u0f72", "bodskad",
                    0, 21, false);
        check_place("\u0f56\u0f7c\u0f51\u0f0b\u0f66\u0f90\u0f51\u0f0b\u0f60\u0f51\u0f72\u0f0b\u0f53\u0f72", "dini", 24,
                    42, false);
    }
}

/* A joined word that is spelled like an ordinary one lends it neither its style nor its place in a reading. */
static void test_joined_words_keep_their_styles(void) {
    const char *text = "\u30bf\u30e2\u30ea\u3055\u3093 \u6771\u4eac";
    fold_convention_set hepburn = {0};
    fold_conventions_add(&hepburn, 28);
    const fold_options options = {.conventions = &hepburn};
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, text, strlen(text), FOLD_TOKENS_INDEX, &options, &list) == FOLD_OK);
    const fold_token *ordinary = NULL;
    const fold_token *tokyo = NULL;
    for (size_t i = 0; i < list.count; i++) {
        const fold_token *token = &list.items[i];
        const char *letters = list.text + token->text;
        if (token->text_len == 9 && memcmp(letters, "tamorisan", 9) == 0 && (token->kind & FOLD_TOKEN_JOINED) == 0u) {
            ordinary = token;
        }
        if (token->text_len == 5 && memcmp(letters, "tokyo", 5) == 0) {
            tokyo = token;
        }
    }
    CHECK(ordinary != NULL);
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) != 0u) {
        CHECK(tokyo != NULL);
        CHECK(ordinary->styles != tokyo->styles);
        fold_style_set both =
            fold_styles_intersect(fold_token_styles(&list, ordinary), fold_token_styles(&list, tokyo));
        CHECK(!fold_styles_agree(both));
    }
    fold_tokens_free(NULL, &list);
}

/* No repetition is lost, however long, and vowels meet across all of them alike. */
static void test_long_repetition(void) {
    enum { MARKS = 300 };
    static const char *const kanji[] = {"\u53cb", "\u671d"};
    static const size_t expected[] = {(MARKS + 1) * 4, (MARKS + 1) * 2 + 1};
    for (size_t k = 0; k < 2; k++) {
        char text[3 + MARKS * 3];
        memcpy(text, kanji[k], 3);
        for (size_t i = 0; i < MARKS; i++) {
            memcpy(text + 3 + i * 3, "\u3005", 3);
        }
        fold_token_list list = {0};
        CHECK(fold_tokens(NULL, NULL, text, sizeof text, FOLD_TOKEN_READING, NULL, &list) == FOLD_OK);
        bool found = (fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) == 0u;
        for (size_t i = 0; i < list.count; i++) {
            found = found || list.items[i].text_len == expected[k];
        }
        CHECK_MSG(found, kanji[k]);
        fold_tokens_free(NULL, &list);
    }
}

/* Every alternate of a long text is there, in space that grows with the text alone. */
static void test_tokens_of_long_text(void) {
    enum { WORDS = 3000 };
    static const char word[] = "\u97f3\u6a02\u89c0\u957f\u91cd";
    size_t len = sizeof word - 1;
    char *text = malloc(len * WORDS);
    CHECK(text != NULL);
    size_t counts[2] = {0};
    for (size_t i = 0; i < WORDS; i++) {
        memcpy(text + i * len, word, len);
    }
    for (size_t half = 0; half < 2; half++) {
        fold_token_list list = {0};
        CHECK(fold_tokens(NULL, NULL, text, len * (WORDS / 2) * (half + 1), FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
        CHECK(list.complete);
        counts[half] = list.count;
        fold_tokens_free(NULL, &list);
    }
    free(text);
    CHECK(counts[0] >= WORDS && counts[1] <= counts[0] * 2 + 8 && counts[1] + 8 >= counts[0] * 2);
}

static size_t count_spelling(const fold_token_list *list, const char *letters) {
    size_t count = 0;
    for (size_t i = 0; i < list->count; i++) {
        count += list->items[i].text_len == strlen(letters) &&
                 memcmp(list->text + list->items[i].text, letters, strlen(letters)) == 0;
    }
    return count;
}

static void test_sound_keys(void) {
    const uint32_t kinds = FOLD_TOKENS_INDEX | FOLD_TOKEN_SOUND;
    CHECK(FOLD_TOKENS_INDEX == 30u);
    check_tokens("Tchaikovsky Chaikovski Schmidt Schmitt Nguy\u1ec5n Nguyen", kinds,
                 "tchaikovsky ~CKVSK chaikovski ~CKVSK schmidt ~SMT schmitt ~SMT nguyen ~NGN nguyen ~NGN");
    check_tokens("Yaa Wii Aah J2 321", kinds, "yaa ~YA wii ~VI aah j2 321");
    check_tokens("Ma Me Mu Mi Ana Annah Mama", kinds, "ma ~MA me ~MI mu ~MU mi ~MI ana ~ANA annah ~ANA mama ~MAMA");
    check_tokens("Bell Abel Lala Rara Anpa Ampa", kinds,
                 "bell ~BAL abel ~ABAL lala ~LALA rara ~RARA anpa ~AMFA ampa ~AMFA");
    check_tokens("Kai Qai Chai Khai", kinds, "kai ~KAI qai ~KAI chai ~CAI khai ~HAI");
    check_tokens("Phil Fill Pill", kinds, "phil ~FAL fill ~FAL pill ~FAL");
    check_tokens("DJ Jo Go So Zo", kinds, "dj ~J jo ~JU go ~GU so ~SU zo ~ZU");
    check_tokens("MLR", FOLD_TOKEN_SURFACE | FOLD_TOKEN_SOUND, "MLR");
    check_tokens("M\u00fcller", FOLD_TOKEN_FOLD | FOLD_TOKEN_SOUND, "muller ~MLR");
    check_tokens("M\u00fcller", FOLD_TOKEN_READING | FOLD_TOKEN_SOUND, "mueller miller ~MLR");
    check_graph("O'Connor", kinds, "0-1 o,0-2 oconnor,0-2 ~ACNR,1-2 connor,1-2 ~CNR");
    check_graph("O'Connor", kinds & ~FOLD_TOKEN_JOINED, "0-1 o,1-2 connor,1-2 ~CNR");
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, "a", 1, FOLD_TOKEN_SOUND, NULL, &list) == FOLD_INVALID_ARGUMENT);
    const char *name = " M\u00fcller";
    CHECK(fold_tokens(NULL, NULL, name, strlen(name), kinds, NULL, &list) == FOLD_OK);
    CHECK(list.complete && list.count == 4 && count_spelling(&list, "~MLR") == 1);
    const fold_token *key = &list.items[3];
    CHECK(key->kind == (FOLD_TOKEN_SOUND | FOLD_TOKEN_BREAK) && key->from == 0 && key->to == 1);
    CHECK(key->begin == 1 && key->end == 7 && key->byte_begin == 1 && key->byte_end == 8);
    fold_convention_set expected = {0};
    fold_style_set styles = {{0}};
    for (size_t i = 0; i < 3; i++) {
        fold_convention_set used = fold_token_conventions(&list, &list.items[i]);
        fold_internal_conventions_join(&expected, &used);
        fold_style_set allowed = fold_token_styles(&list, &list.items[i]);
        for (size_t j = 0; j < sizeof styles.bits / sizeof styles.bits[0]; j++) {
            styles.bits[j] |= allowed.bits[j];
        }
    }
    fold_convention_set actual = fold_token_conventions(&list, key);
    CHECK(!fold_conventions_is_empty(&actual) && memcmp(&actual, &expected, sizeof actual) == 0);
    fold_style_set found = fold_token_styles(&list, key);
    CHECK(memcmp(&found, &styles, sizeof styles) == 0);
    fold_tokens_free(NULL, &list);
    const fold_convention_set none = {0};
    const fold_options options = {.conventions = &none};
    CHECK(fold_tokens(NULL, NULL, name, strlen(name), kinds, &options, &list) == FOLD_OK);
    CHECK(list.complete && list.count == 2 && count_spelling(&list, "~MLR") == 1);
    CHECK(list.items[1].conventions == 0);
    fold_tokens_free(NULL, &list);
    if ((fold_tables_profile_flags(NULL) & FOLD_PROFILE_FULL) != 0u) {
        const char *wangfei = "\u738b\u83f2";
        fold_convention_set pinyin = fold_conventions_default(NULL);
        fold_conventions_remove(&pinyin, FOLD_ID_CHINESE_LOCAL_NAMES);
        const fold_options mandarin = {.conventions = &pinyin};
        CHECK(fold_tokens(NULL, NULL, wangfei, strlen(wangfei), kinds, &mandarin, &list) == FOLD_OK);
        CHECK(count_spelling(&list, "~VNGF") == 1);
        fold_tokens_free(NULL, &list);
        /* Wang and Wong share the sound key but only one admits a local spelling on the next word. */
        CHECK(fold_tokens(NULL, NULL, wangfei, strlen(wangfei), kinds, NULL, &list) == FOLD_OK);
        CHECK(count_spelling(&list, "~VNGF") == 2);
        bool saw_local = false;
        bool saw_pinyin = false;
        for (size_t i = 0; i < list.count; i++) {
            if ((list.items[i].kind & FOLD_TOKEN_SOUND) != 0u && list.items[i].text_len == 5) {
                key = &list.items[i];
                fold_convention_set spelling = fold_token_conventions(&list, key);
                bool local = fold_conventions_has(&spelling, FOLD_ID_CHINESE_LOCAL_NAMES);
                bool standard = fold_conventions_has(&spelling, FOLD_ID_CHINESE_PINYIN);
                CHECK(local != standard);
                saw_local |= local;
                saw_pinyin |= standard;
                CHECK(key->kind == (FOLD_TOKEN_UNSPACED | FOLD_TOKEN_JOINED | FOLD_TOKEN_SOUND));
                CHECK(key->from == 0 && key->to == list.last && key->begin == 0 && key->end == 2);
                CHECK(key->byte_begin == 0 && key->byte_end == 6);
            }
        }
        CHECK(saw_local && saw_pinyin);
        fold_tokens_free(NULL, &list);
    }
}

/* Two readings allow (1,1) and (2,2). A shared key must never admit (1,2) or (2,1). */
static void test_sound_styles(void) {
    fold_allocator alloc;
    CHECK(fold_internal_resolve_alloc(NULL, &alloc) == FOLD_OK);
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, "sam sem", 7, FOLD_TOKEN_FOLD, NULL, &list) == FOLD_OK);
    CHECK(list.count == 2);
    list.items[1].from = 0;
    list.items[1].to = 1;
    list.items[1].begin = 0;
    list.items[1].byte_begin = 0;
    list.items[1].end = 3;
    list.items[1].byte_end = 3;
    list.items[1].kind = FOLD_TOKEN_FOLD;
    list.last = 1;
    fold_set_pool pool = {0};
    fold_style_set set = fold_token_styles(&list, &list.items[0]);
    for (size_t i = 0; i < 2; i++) {
        set.bits[0] = UINT64_MAX ^ (i == 0 ? UINT64_C(0xFEFE) : UINT64_C(0xFDFD));
        CHECK(fold_internal_put_styles(&alloc, &pool, &set, &list.items[i].styles) == FOLD_OK);
    }
    list.styles = pool.sets;
    list.style_count = pool.count;
    list.style_cap = pool.capacity;
    CHECK(fold_internal_add_sounds(fold_tables_default(), &alloc, FOLD_TOKEN_FOLD, &list) == FOLD_OK);
    CHECK(count_spelling(&list, "~SAM") == 2);
    for (size_t i = 2; i < list.count; i++) {
        CHECK(list.items[i].styles == list.items[i - 2].styles);
    }
    fold_tokens_free(NULL, &list);
}

/* A set keeps its number however many there are. */
static void test_set_pool(void) {
    fold_allocator alloc;
    CHECK(fold_internal_resolve_alloc(NULL, &alloc) == FOLD_OK);
    fold_set_pool pool = {0};
    for (uint32_t round = 0; round < 2; round++) {
        for (uint32_t i = 0; i < 1000; i++) {
            const fold_convention_set set = {{i, 0, i % 7u, 0}};
            uint32_t number = 0;
            CHECK(fold_internal_put_set(&alloc, &pool, &set, sizeof set, &number) == FOLD_OK && number == i + 1u);
        }
    }
    CHECK(pool.count == 1000 && pool.slot_capacity >= 2000);
    fold_internal_free_slots(&alloc, &pool);
    fold_internal_free(&alloc, pool.sets, pool.capacity * sizeof(fold_convention_set), alignof(uint64_t));
}

/* Independent Thai word edges have no seven-choice limit. Korean choices within one token still combine. */
static void test_tokens_spelling_limit(void) {
    static const struct {
        const char *text;
        const char *last;
        size_t fits; /* How many copies leave every spelling of last. */
    } runs[] = {{"\u0e23\u0e32\u0e0a\u0e1a\u0e38\u0e23\u0e35", "\u0e40\u0e1e\u0e0a\u0e23\u0e1a\u0e38\u0e23\u0e35", 6},
                {"\uc26c", "", 7}};
    const uint32_t kinds[] = {FOLD_TOKENS_INDEX, FOLD_TOKENS_INDEX & ~FOLD_TOKEN_JOINED,
                              FOLD_TOKENS_INDEX | FOLD_TOKEN_SOUND};
    for (size_t run = 0; run < 2; run++) {
        for (size_t extra = 0; extra < 6; extra++) {
            char text[512] = "";
            for (size_t i = 0; i < runs[run].fits + (extra & 1u); i++) {
                strcat(text, runs[run].text);
            }
            strcat(text, runs[run].last);
            fold_token_list list = {0};
            CHECK(fold_tokens(NULL, NULL, text, strlen(text), kinds[extra >> 1], NULL, &list) == FOLD_OK);
            CHECK_MSG(list.complete == (run == 0 || (extra & 1u) == 0u), text);
            CHECK_MSG(run > 0 || count_spelling(&list, "phetburee") > 0, text);
            fold_tokens_free(NULL, &list);
            fold_all_result all = {0};
            CHECK(fold_all(NULL, NULL, text, strlen(text), NULL, &all) == FOLD_OK && !all.complete);
            fold_all_free(NULL, &all);
        }
    }
    char repeated[2048] = "";
    for (size_t i = 0; i < 48; ++i) {
        strcat(repeated, runs[0].text);
    }
    strcat(repeated, runs[0].last);
    fold_token_list long_run = {0};
    CHECK(fold_tokens(NULL, NULL, repeated, strlen(repeated), FOLD_TOKENS_INDEX, NULL, &long_run) == FOLD_OK);
    CHECK(long_run.complete && count_spelling(&long_run, "ratburee") == 48 &&
          count_spelling(&long_run, "phetburee") == 1 && long_run.count < 600);
    fold_tokens_free(NULL, &long_run);
    static const char repeat[] = "\u0e46";
    repeated[0] = '\0';
    strcat(repeated, runs[0].text);
    strcat(repeated, repeat);
    strcat(repeated, repeat);
    strcat(repeated, runs[0].last);
    check_ways_are_readings(repeated);
    fold_all_result all = {0};
    CHECK(fold_all(NULL, NULL, "M\u00fcller", 7, NULL, &all) == FOLD_OK && all.complete);
    fold_all_free(NULL, &all);
    CHECK(fold_all(NULL, NULL, "Muller", 6, NULL, &all) == FOLD_OK && all.complete);
    fold_all_free(NULL, &all);
}

static void test_tokens_arguments(void) {
    fold_token_list list = {0};
    CHECK(fold_tokens(NULL, NULL, "a", 1, 0, NULL, &list) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_tokens(NULL, NULL, "a", 1, FOLD_TOKEN_JOINED, NULL, &list) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_tokens(NULL, NULL, "a", 1, FOLD_TOKEN_FOLD | UINT32_C(1) << 30, NULL, &list) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_tokens(NULL, NULL, NULL, 1, FOLD_TOKEN_FOLD, NULL, &list) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_tokens(NULL, NULL, "a", 1, FOLD_TOKEN_FOLD, NULL, NULL) == FOLD_INVALID_ARGUMENT);
    CHECK(fold_tokens(NULL, NULL, NULL, 0, FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    CHECK(list.count == 0 && list.last == 0 && list.complete);
    fold_tokens_free(NULL, &list);
    fold_tokens_free(NULL, &list);
    fold_tokens_free(NULL, NULL);
}

static void test_shared_style_sets(void) {
    fold_token_list list = {0};
    const char text[] = "Müller Müller";
    CHECK(fold_tokens(NULL, NULL, text, sizeof text - 1, FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    CHECK(list.count == 6 && list.style_count == 3);
    for (size_t i = 0; i < 3; i++) {
        CHECK(list.items[i].styles == list.items[i + 3].styles);
        fold_style_set a = fold_token_styles(&list, &list.items[i]);
        for (size_t j = 0; j < 3; j++) {
            fold_style_set b = fold_token_styles(&list, &list.items[j + 3]);
            CHECK(fold_styles_agree(fold_styles_intersect(a, b)) == (i == j));
        }
    }
    fold_tokens_free(NULL, &list);
    CHECK(list.styles == NULL && list.style_count == 0 && list.style_cap == 0);
    CHECK(fold_tokens(NULL, NULL, "a b", 3, FOLD_TOKENS_INDEX, NULL, &list) == FOLD_OK);
    CHECK(list.style_count == 0 && list.items[0].styles == 0 && list.items[1].styles == 0);
    CHECK(fold_styles_agree(fold_token_styles(&list, &list.items[0])));
    fold_tokens_free(NULL, &list);
}

void test_tokens(void) {
    test_shared_style_sets();
    test_sound_keys();
    test_sound_styles();
    test_set_pool();
    test_tokens_of();
    test_tokens_of_latin();
    test_tokens_queries_find_their_text();
    test_tokens_line_up();
    test_tokens_have_sources();
    test_name_sources();
    test_silent_letters_have_sources();
    test_unspaced_scripts_are_marked();
    test_kana_credits();
    test_joined_readings();
    test_selected_joins();
    test_primary_join();
    test_long_joins();
    test_ways_are_readings();
    test_han_spellings();
    test_written_breaks();
    test_article_sources();
    test_marks_have_sources();
    test_joined_words_keep_their_styles();
    test_long_repetition();
    test_tokens_of_long_text();
    test_tokens_spelling_limit();
    check_ways_are_readings("\uae40\uc120\ud638 \uae40\uc218\ud604 \uae40\uc120\ud638");
    check_ways_are_readings("\uae40\uc120\ud638 \u0e23\u0e32\u0e0a\u0e1a\u0e38\u0e23\u0e35 \uae40\uc120\ud638");
    test_tokens_arguments();
}
