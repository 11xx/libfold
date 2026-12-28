#include "stress.h"

/* Texts of each script, with names, dictionary words and choices of reading. */
static const char *const panel[] = {
    "Motörhead Đorđe Müller Beyoncé Nguyễn Huệ O'Brien d'Arc İstanbul ﬁn",
    "Ευχαριστώ μπουζούκι Άγγελος Γιάννης",
    "Привет Шостакович Київ Горбачёв Ђорђе Минск щука",
    "Երևան Արամ თბილისი გიორგი",
    "محمد عبد الرحمن الشمس گلستان پاکستان کتاب",
    "שלום ירושלים ג'ורג' צ'רצ'יל חַוָּה",
    "ܫܠܡܐ ދިވެހި ރާއްޖެ",
    "नमस्ते श्रीकृष्ण বাংলা ਪੰਜਾਬੀ தமிழ் తెలుగు ಕನ್ನಡ മലയാളം සිංහල",
    "ខ្មែរ ភ្នំពេញ မြန်မာ ရန်ကုန်",
    "สวัสดี กรุงเทพ ต่างๆ เด็ก ๆ ประเทศไทย",
    "ສະບາຍດີ ລາວ ວຽງຈັນ ຫຼາຍໆ",
    "བཀྲ་ཤིས་བདེ་ལེགས། འབྲུག་",
    "きゃりーぱみゅぱみゅ っか カ゛ ｶﾞ コーヒー ひゞき",
    "東京の夜に駆ける 坂本龍一 三つ 人々 食べる 行った 一本",
    "音樂觀 重庆银行 一下儿 長大 西藏 香港 張學友 陳 台北",
    "김연아 서울역 독립문 한국 좋다 못하다 이ᄒᆞᆫ",
    "①Ａ㎏ゟ ㍿ ﷺ ﷽ 𠮷 𝓗𝓮 ½ ☃ 👩‍👩‍👧",
    "q\u0323\u0307\u0301 e\u0301\u0327 \u1100\u1161\u11A8 \xFF\xC3 \xED\xA0\x80\x01\x7F",
    "The Quick brown fox's den, 1999",
};

enum { PANEL = sizeof panel / sizeof panel[0], LONGEST = 1200, QUICK = 4, THOROUGH = 60 };

const char *stress_panel(size_t index) {
    return panel[index];
}

size_t stress_panel_count(void) {
    return PANEL;
}

static struct {
    char *text;
    size_t *lines;
    size_t count;
} corpus;

static void corpus_load(void) {
    enum { MOST = 1 << 20 };
    FILE *f = fopen(FOLD_CASES_PATH, "rb");
    CHECK(f != NULL);
    corpus.text = malloc(MOST);
    corpus.lines = malloc((MOST / 2) * sizeof *corpus.lines);
    CHECK(corpus.text != NULL && corpus.lines != NULL);
    size_t size = fread(corpus.text, 1, MOST - 1, f);
    CHECK(size > 0 && size < MOST - 1);
    (void)fclose(f);
    corpus.text[size] = '\0';
    for (size_t at = 0; at < size; at += strcspn(corpus.text + at, "\n") + 1) {
        if (corpus.text[at] != '#' && corpus.text[at] != '\n') {
            corpus.lines[corpus.count++] = at;
        }
    }
}

const char *stress_corpus(size_t number, size_t *len) {
    const char *line = corpus.text + corpus.lines[number % corpus.count];
    *len = strcspn(line, "\t\n");
    return line;
}

char *stress_repeat(const char *text, size_t len, size_t most, bool spaced, size_t *out_len) {
    char *all = malloc(most + len + 2);
    CHECK(all != NULL);
    size_t at = 0;
    do {
        memcpy(all + at, text, len);
        at += len;
        if (spaced) {
            all[at++] = ' ';
        }
    } while (at + len + 1 <= most);
    all[at] = '\0';
    *out_len = at;
    return all;
}

/* Take the spaces out, which leaves words of a script against each other. */
static size_t squeeze(char *text, size_t len) {
    size_t out = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] != ' ') {
            text[out++] = text[i];
        }
    }
    text[out] = '\0';
    return out;
}

static size_t allocation_calls(const fold_tables *t, const char *text, size_t len, bool can_realloc, size_t most) {
    static const uint32_t kinds[] = {
        FOLD_TOKENS_INDEX,
        FOLD_TOKEN_SURFACE,
        FOLD_TOKEN_CHARACTER,
        FOLD_TOKEN_FOLD | FOLD_TOKEN_SOUND | FOLD_TOKEN_JOINED,
        FOLD_TOKEN_READING | FOLD_TOKEN_SILENT,
        FOLD_TOKENS_INDEX | FOLD_TOKEN_SURFACE | FOLD_TOKEN_SILENT | FOLD_TOKEN_SOUND,
    };
    const fold_convention_set every = fold_conventions_all();
    const fold_convention_set none = {0};
    const fold_options options[] = {{0}, {.conventions = &every}, {.conventions = &none}};
    size_t calls = 0;
    for (size_t k = CALL_PRIMARY; k <= CALL_NFC; k++) {
        calls += stress_allocations(&(stress_call){.kind = (call_kind)k}, t, text, len, can_realloc, most);
    }
    calls += stress_allocations(&(stress_call){.kind = CALL_CENSUS}, t, text, len, can_realloc, most);
    for (size_t o = 0; o < sizeof options / sizeof options[0]; o++) {
        stress_call call = {.kind = CALL_SEGMENTS, .options = &options[o]};
        calls += stress_allocations(&call, t, text, len, can_realloc, most);
        call.kind = CALL_ALL;
        calls += stress_allocations(&call, t, text, len, can_realloc, most);
        call.kind = CALL_TOKENS;
        for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
            call.kinds = kinds[k];
            calls += stress_allocations(&call, t, text, len, can_realloc, most);
        }
    }
    return calls;
}

/* Every other text is folded with tables that were loaded. The sizes are around the first storage of the buffers. */
static void test_allocations(size_t most, size_t part, size_t parts) {
    static const size_t sizes[] = {1, 100, 200, 400, 800, LONGEST};
    size_t size_count = most == QUICK ? 2 : sizeof sizes / sizeof sizes[0];
    const fold_tables *loaded = stress_load();
    size_t calls = allocation_calls(loaded, NULL, 0, true, most);
    for (size_t i = part; i < PANEL; i += parts) {
        for (size_t s = 0; s < size_count; s++) {
            for (size_t spaced = 0; spaced < 2; spaced++) {
                size_t len = 0;
                char *text = stress_repeat(panel[i], strlen(panel[i]), sizes[s], spaced != 0, &len);
                len = spaced == 0 ? squeeze(text, len) : len;
                calls += allocation_calls((i + spaced) % 2 == 0 ? loaded : NULL, text, len, s % 2 == 0, most);
                free(text);
            }
        }
    }
    stress_unload(loaded);
    printf("stress: %zu allocations\n", calls);
}

/* Without arguments, a short run of everything. The others are parts of a long run, to be divided between processes:
 *   stress allocations PART PARTS | stress growth BYTES | stress tables FIRST COUNT [names every damaged file] */
int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "";
    size_t first = argc > 2 ? (size_t)strtoul(argv[2], NULL, 10) : 0;
    size_t second = argc > 3 ? (size_t)strtoul(argv[3], NULL, 10) : 1;
    corpus_load();
    if (strcmp(mode, "allocations") == 0 && second > 0) {
        test_allocations(THOROUGH, first, second);
    } else if (strcmp(mode, "tables") == 0) {
        stress_tables(first, second, argc > 4);
    } else if (strcmp(mode, "growth") == 0) {
        stress_growth(first);
    } else {
        test_allocations(QUICK, 0, 1);
        stress_cut_tables();
        stress_tables(1, 60, false);
        stress_texts();
        stress_growth(400);
    }
    free(corpus.lines);
    free(corpus.text);
    return 0;
}
