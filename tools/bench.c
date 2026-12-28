/* Time each public operation on each file. Lines are texts; output is "file operation nanoseconds", per line.
 * tools/bench.py builds one of these per revision and compares them. */
#define _POSIX_C_SOURCE 200809L

#include "fold.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct line {
    const char *text;
    size_t len;
} line;

typedef fold_status (*operation)(const line *in, fold_result *out);

static fold_status run_text(const line *in, fold_result *out) {
    return fold_text(NULL, NULL, in->text, in->len, out);
}

static fold_status run_segments(const line *in, fold_result *out) {
    return fold_segments(NULL, NULL, in->text, in->len, NULL, NULL, out);
}

static fold_status time_tokens(const line *in, uint32_t kinds) {
    fold_token_list list = {0};
    fold_status status = fold_tokens(NULL, NULL, in->text, in->len, kinds, NULL, &list);
    fold_tokens_free(NULL, &list);
    return status;
}

static fold_status run_tokens(const line *in, fold_result *out) {
    (void)out;
    return time_tokens(in, FOLD_TOKENS_INDEX);
}

static fold_status run_query(const line *in, fold_result *out) {
    (void)out;
    return time_tokens(in, FOLD_TOKEN_FOLD);
}

static fold_status run_surface(const line *in, fold_result *out) {
    (void)out;
    return time_tokens(in, FOLD_TOKEN_SURFACE);
}

static fold_status run_all(const line *in, fold_result *out) {
    (void)out;
    fold_all_result all = {0};
    fold_status status = fold_all(NULL, NULL, in->text, in->len, NULL, &all);
    fold_all_free(NULL, &all);
    return status;
}

static const struct {
    const char *name;
    operation run;
} OPERATIONS[] = {
    {"text", run_text},     {"all", run_all},     {"segments", run_segments},
    {"tokens", run_tokens}, {"query", run_query}, {"surface", run_surface},
};

/* Processor time, which does not pass while another program has the processor. */
static double now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

static void run_lines(operation run, const line *lines, size_t count) {
    for (size_t i = 0; i < count; i++) {
        fold_result out = {0};
        if (run(&lines[i], &out) != FOLD_OK) {
            fprintf(stderr, "bench: fold failed on: %s\n", lines[i].text);
            exit(1);
        }
        fold_result_free(NULL, &out);
    }
}

/* The best of a few slices, each long enough to time, in nanoseconds per line. */
static double time_operation(operation run, const line *lines, size_t count) {
    enum { SLICES = 5, SHORTEST_SLICE_NS = 400000 };
    double best = 0;
    for (int slice = 0; slice < SLICES; slice++) {
        double begin = now_ns();
        double elapsed = 0;
        size_t passes = 0;
        do {
            run_lines(run, lines, count);
            passes++;
            elapsed = now_ns() - begin;
        } while (elapsed < SHORTEST_SLICE_NS);
        double each = elapsed / (double)(passes * count);
        best = slice == 0 || each < best ? each : best;
    }
    return best;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f == NULL || fseek(f, 0, SEEK_END) != 0) {
        perror(path);
        exit(1);
    }
    long size = ftell(f);
    char *data = size >= 0 ? malloc((size_t)size + 1) : NULL;
    if (data == NULL || fseek(f, 0, SEEK_SET) != 0 || fread(data, 1, (size_t)size, f) != (size_t)size) {
        perror(path);
        exit(1);
    }
    data[size] = '\0';
    fclose(f);
    return data;
}

int main(int argc, char **argv) {
    enum { MAX_LINES = 4096 };
    line *lines = malloc(MAX_LINES * sizeof *lines);
    if (lines == NULL) {
        return 1;
    }
    for (int a = 1; a < argc; a++) {
        char *data = read_file(argv[a]);
        size_t count = 0;
        for (char *p = strtok(data, "\n"); p != NULL && count < MAX_LINES; p = strtok(NULL, "\n")) {
            lines[count++] = (line){.text = p, .len = strlen(p)};
        }
        for (size_t i = 0; count > 0 && i < sizeof OPERATIONS / sizeof OPERATIONS[0]; i++) {
            printf("%s %s %.1f\n", argv[a], OPERATIONS[i].name, time_operation(OPERATIONS[i].run, lines, count));
        }
        free(data);
    }
    free(lines);
    return 0;
}
