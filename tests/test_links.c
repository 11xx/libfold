#include "check.h"

/* The links files of data/links with the names of match_cases.tsv. */
enum {
    FILES = 2, /* The last columns of the cases are in the order of their names. */
    FIRST_EXPECTED = 7,
    COLUMNS = FIRST_EXPECTED + FILES,
};

static const char *const paths[FILES] = {"data/links/links.full", "data/links/links.small"};

typedef struct links_file {
    unsigned char *data;
    void *storage;
    const fold_links *links;
} links_file;

static links_file open_links(const char *path) {
    links_file file = {0};
    FILE *in = fopen(path, "rb");
    CHECK_MSG(in != NULL && fseek(in, 0, SEEK_END) == 0, path);
    long size = ftell(in);
    CHECK_MSG(size > 0 && fseek(in, 0, SEEK_SET) == 0, path);
    file.data = malloc((size_t)size);
    file.storage = malloc(fold_links_storage_size());
    CHECK(file.data != NULL && file.storage != NULL);
    CHECK_MSG(fread(file.data, 1, (size_t)size, in) == (size_t)size, path);
    fclose(in);
    CHECK_MSG(fold_links_from_memory(file.data, (size_t)size, file.storage, fold_links_storage_size(), &file.links) ==
                  FOLD_OK,
              path);
    return file;
}

static fold_match_name *prepare(const fold_links *links, const char *language, const char *text) {
    fold_match_name *name = NULL;
    CHECK_MSG(fold_match_prepare_text(links, NULL, NULL, language, strlen(language), text, strlen(text), &name) ==
                  FOLD_OK,
              text);
    return name;
}

/* The answer and the score, such as match 785, or the answer alone when a name has no reading. */
static void judge(const fold_links *links, char *const column[COLUMNS], char *out, size_t size) {
    static const char *const answers[] = {
        [FOLD_ANSWER_NO_MATCH] = "no",
        [FOLD_ANSWER_REVIEW] = "review",
        [FOLD_ANSWER_MATCH] = "match",
    };
    fold_match_cutoffs cutoffs;
    fold_match match;
    fold_match back;
    fold_match_name *a = prepare(links, column[1], column[2]);
    fold_match_name *b = prepare(links, column[4], column[5]);
    CHECK_MSG(fold_links_cutoffs(links, column[0], strlen(column[0]), &cutoffs) == FOLD_OK, column[0]);
    CHECK(fold_match_compare(NULL, a, b, &match) == FOLD_OK && fold_match_compare(NULL, b, a, &back) == FOLD_OK);
    CHECK_MSG(match.score == back.score, column[2]);
    fold_match_answer answer = fold_match_decide(&match, &cutoffs, (uint32_t)strtoul(column[3], NULL, 10),
                                                 (uint32_t)strtoul(column[6], NULL, 10));
    if (match.comparable) {
        snprintf(out, size, "%s %ld", answers[answer.answer], (long)answer.score);
    } else {
        snprintf(out, size, "%s", answers[answer.answer]);
    }
    fold_match_free(NULL, a);
    fold_match_free(NULL, b);
}

/* Print every case that differs before failing, so that a new reading can be judged as a whole. */
static void test_cases(const links_file files[FILES]) {
    FILE *cases = fopen("tests/match_cases.tsv", "rb");
    CHECK(cases != NULL);
    char line[1024];
    size_t count = 0;
    size_t wrong = 0;
    while (fgets(line, sizeof line, cases) != NULL) {
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '#' || line[0] == '\0') {
            continue;
        }
        char *column[COLUMNS] = {line};
        for (size_t i = 1; i < COLUMNS; i++) {
            char *tab = strchr(column[i - 1], '\t');
            CHECK_MSG(tab != NULL, line);
            *tab = '\0';
            column[i] = tab + 1;
        }
        for (size_t f = 0; f < FILES; f++) {
            char found[64];
            judge(files[f].links, column, found, sizeof found);
            if (strcmp(found, column[FIRST_EXPECTED + f]) != 0) {
                fprintf(stderr, "%s: %s beside %s gives %s, not %s\n", paths[f], column[2], column[5], found,
                        column[FIRST_EXPECTED + f]);
                wrong++;
            }
        }
        count++;
    }
    fclose(cases);
    CHECK(count >= 40);
    CHECK(wrong == 0);
}

void test_links(void) {
    links_file files[FILES];
    for (size_t f = 0; f < FILES; f++) {
        files[f] = open_links(paths[f]);
    }
    test_cases(files);
    for (size_t f = 0; f < FILES; f++) {
        free(files[f].storage);
        free(files[f].data);
    }
}
