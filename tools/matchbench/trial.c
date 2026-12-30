/* Score pairs of names with the library itself. Usage: trial LINKS LABELS PAIRS OUTPUT. LABELS has a language, a tab
 * and a spelling on each line, PAIRS has two 32-bit line numbers for each pair. Writes one 32-bit score for each. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fold.h>

static void fail(const char *what) {
    fprintf(stderr, "FAIL: %s\n", what);
    exit(1);
}

static unsigned char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (f == NULL || fseek(f, 0, SEEK_END) != 0) {
        fail(path);
    }
    long end = ftell(f);
    rewind(f);
    unsigned char *data = malloc((size_t)end + 1);
    if (data == NULL || fread(data, 1, (size_t)end, f) != (size_t)end) {
        fail(path);
    }
    fclose(f);
    data[end] = '\0';
    *size = (size_t)end;
    return data;
}

int main(int argc, char **argv) {
    if (argc != 5) {
        fail("usage: trial LINKS LABELS PAIRS OUTPUT");
    }
    size_t size;
    unsigned char *file = read_file(argv[1], &size);
    void *storage = malloc(fold_links_storage_size());
    const fold_links *links = NULL;
    if (fold_links_from_memory(file, size, storage, fold_links_storage_size(), &links) != FOLD_OK) {
        fail("the links file is refused");
    }
    size_t text_size;
    char *text = (char *)read_file(argv[2], &text_size);
    size_t count = 0;
    for (size_t i = 0; i < text_size; i++) {
        count += text[i] == '\n';
    }
    fold_match_name **names = calloc(count, sizeof(fold_match_name *));
    for (size_t i = 0; i < count; i++) {
        size_t language = strcspn(text, "\t");
        size_t len = strcspn(text + language + 1, "\n");
        if (fold_match_prepare_text(links, NULL, NULL, text, language, text + language + 1, len, &names[i]) !=
            FOLD_OK) {
            fail("a name cannot be prepared");
        }
        text += language + len + 2;
    }
    size_t pair_size;
    unsigned char *pairs = read_file(argv[3], &pair_size);
    FILE *out = fopen(argv[4], "wb");
    for (size_t i = 0; i + 8 <= pair_size; i += 8) {
        int32_t pair[2];
        fold_match match;
        memcpy(pair, pairs + i, sizeof pair);
        if (out == NULL || fold_match_compare(NULL, names[pair[0]], names[pair[1]], &match) != FOLD_OK ||
            fwrite(&match.score, sizeof match.score, 1, out) != 1) {
            fail("a pair cannot be scored");
        }
    }
    return fclose(out) == 0 ? 0 : 1;
}
