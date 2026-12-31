/* Turn the learned weights of a reference into links files, then compare every cost and every score with it.
 * Usage: match_reference REFERENCE OUTPUT, after running the reference's own check. */
#include "links_model.h"

#include <time.h>

typedef struct names {
    fold_match_name **items;
    size_t count;
} names;

/* One name a line: item, part, language, and its readings between bars. */
static names read_names(const fold_links *links, const char *root, const char *set) {
    buffer file = read_profile_file(root, "", set, "/strings.R");
    names out = {0};
    for (size_t i = 0; i < file.size; i++) {
        out.count += file.data[i] == '\n';
    }
    out.items = get(out.count, sizeof(fold_match_name *));
    char *line = (char *)file.data;
    for (size_t n = 0; n < out.count; n++) {
        char *end = strchr(line, '\n');
        const char *language = strchr(strchr(line, '\t') + 1, '\t') + 1;
        size_t language_len = strcspn(language, "\t");
        fold_match_reading readings[2 * FOLD_MATCH_READINGS];
        size_t count = 0;
        for (const char *at = language + language_len + 1; at < end;) {
            size_t len = strcspn(at, "|\n");
            if (count == sizeof readings / sizeof *readings) {
                fail("too many readings", set);
            }
            readings[count++] = (fold_match_reading){.text = at, .len = len};
            at += len + 1;
        }
        uint32_t number;
        if (fold_links_language(links, language, language_len, &number) != FOLD_OK ||
            fold_match_prepare(links, NULL, number, readings, count, &out.items[n]) != FOLD_OK) {
            fail("a name could not be prepared", set);
        }
        line = end + 1;
    }
    free(file.data);
    return out;
}

/* The reference has no charge for several readings, divides by the unit and marks a name without readings with -1e9. */
static float as_reference(const fold_match *match, const fold_match_name *a, const fold_match_name *b) {
    int32_t charge = fold_internal_match_charge(a) + fold_internal_match_charge(b);
    return match->comparable ? (float)(match->score + charge) / (float)FOLD_MATCH_UNIT : -1e9f;
}

static size_t check_pairs(const char *root, const names *all, const char *set, const char *kind, const char *profile) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/pairs.%s", set, kind);
    buffer pairs = read_file(root, path);
    snprintf(path, sizeof path, "expected/%s/out.%s.%s", set, profile, kind);
    buffer expected = read_file(root, path);
    size_t count = pairs.size / 8;
    if (count == 0 || expected.size != count * 4) {
        fail("pairs and scores differ in number", path);
    }
    size_t wrong = 0;
    clock_t start = clock();
    for (size_t i = 0; i < count; i++) {
        uint32_t a = fold_read_u32(pairs.data, i * 8);
        uint32_t b = fold_read_u32(pairs.data, i * 8 + 4);
        fold_match match;
        if (a >= all->count || b >= all->count ||
            fold_match_compare(NULL, all->items[a], all->items[b], &match) != FOLD_OK) {
            fail("a pair could not be compared", path);
        }
        float score = as_reference(&match, all->items[a], all->items[b]);
        if (memcmp(&score, expected.data + i * 4, sizeof score) != 0) {
            float other;
            memcpy(&other, expected.data + i * 4, sizeof other);
            if (wrong++ < 5) {
                printf("  pair %zu, names %u and %u: %.5f, expected %.5f\n", i, a, b, (double)score, (double)other);
            }
        }
    }
    double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
    printf("%s: %zu scores compared, %zu differ, %.1f us a pair\n", path, count, wrong, 1e6 * seconds / (double)count);
    free(pairs.data);
    free(expected.data);
    return wrong;
}

static size_t check_scores(const char *root, const fold_links *links, const char *profile) {
    static const char *const kinds[2][5] = {{"peoplecal", "peopletest", "citiescal", "citiestest"},
                                            {"peopletest", "citiestest"}};
    static const char *const sets[2] = {"dev", "sealed"};
    size_t wrong = 0;
    for (size_t s = 0; s < 2; s++) {
        names all = read_names(links, root, sets[s]);
        for (size_t k = 0; kinds[s][k] != NULL; k++) {
            wrong += check_pairs(root, &all, sets[s], kinds[s][k], profile);
        }
        for (size_t i = 0; i < all.count; i++) {
            fold_match_free(NULL, all.items[i]);
        }
        free(all.items);
    }
    return wrong;
}

int main(int argc, char **argv) {
    /* From tools/matchbench/trials/2026-12-cutoffs.md. */
    static const struct {
        const char *name;
        link_cutoffs cutoffs[LINK_KINDS];
    } profiles[] = {
        {"full", {{"people", 256, 488}, {"places", 258, 510}}},
        {"small", {{"people", 264, 516}, {"places", 266, 517}}},
    };
    if (argc != 3) {
        fprintf(stderr, "usage: %s REFERENCE OUTPUT\n", argv[0]);
        return 2;
    }
    size_t wrong = 0;
    for (size_t p = 0; p < 2; p++) {
        char folder[MAX_PATH];
        char path[MAX_PATH];
        if (snprintf(folder, sizeof folder, "%s/dev", argv[1]) >= (int)sizeof folder ||
            snprintf(path, sizeof path, "%s/links.%s", argv[2], profiles[p].name) >= (int)sizeof path) {
            fail("path too long", argv[1]);
        }
        buffer file = build_links(folder, "R", profiles[p].name, profiles[p].cutoffs, path);
        void *storage = get(1, fold_links_storage_size());
        const fold_links *links = NULL;
        if (fold_links_from_memory(file.data, file.size, storage, fold_links_storage_size(), &links) != FOLD_OK) {
            fail("the library refuses the links", path);
        }
        wrong += check_scores(argv[1], links, profiles[p].name);
        free(storage);
        free(file.data);
    }
    puts(wrong == 0 ? "every score matches the reference" : "FAIL: scores differ from the reference");
    return wrong != 0;
}
