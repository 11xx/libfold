#include "fold.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum cli_mode {
    CLI_MODE_SEGMENTS = 0,
    CLI_MODE_PRIMARY,
    CLI_MODE_FTS,
    CLI_MODE_FTS_SURFACE,
    CLI_MODE_EXPLAIN,
    CLI_MODE_CENSUS,
    CLI_MODE_SIGNATURE,
    CLI_MODE_PROFILE,
    CLI_MODE_LIST_CONVENTIONS,
    CLI_MODE_HELP,
} cli_mode;

typedef struct cli_args {
    cli_mode mode;
    bool chooses;
    fold_convention_set chosen;
} cli_args;

static const struct {
    const char *flag;
    cli_mode mode;
    const char *help;
} MODES[] = {
    {"--segments", CLI_MODE_SEGMENTS, "the primary fold and each reading, separated by U+001F (default)"},
    {"--primary", CLI_MODE_PRIMARY, "the primary fold"},
    {"--fts", CLI_MODE_FTS, "search tokens"},
    {"--fts-surface", CLI_MODE_FTS_SURFACE, "search tokens as written"},
    {"--explain", CLI_MODE_EXPLAIN, "each reading with its conventions and the characters it changed"},
    {"--census", CLI_MODE_CENSUS, "how many Chinese readings the text has"},
    {"--list-conventions", CLI_MODE_LIST_CONVENTIONS, "every convention with its languages"},
    {"--signature", CLI_MODE_SIGNATURE, "the value to store beside saved output"},
    {"--profile", CLI_MODE_PROFILE, "the data profile"},
    {"--help", CLI_MODE_HELP, "this text"},
};

static void print_usage(FILE *stream, const char *prog) {
    fprintf(stream, "usage: %s [MODE] [--conventions NAME[,NAME]...] < lines\n\n", prog);
    for (size_t i = 0; i < sizeof MODES / sizeof MODES[0]; i++) {
        fprintf(stream, "  %-19s %s\n", MODES[i].flag, MODES[i].help);
    }
    fputs("\nA NAME is a convention (latin-german) or a language (pt). Without --conventions, every one is used.\n",
          stream);
}

static bool add_conventions(const char *names, fold_convention_set *set) {
    for (const char *name = names;; name++) {
        size_t len = strcspn(name, ",");
        if (fold_conventions_find(NULL, name, len, set) != FOLD_OK) {
            fprintf(stderr, "fold-cli: no convention or language is called '%.*s'; see --list-conventions\n", (int)len,
                    name);
            return false;
        }
        name += len;
        if (*name == '\0') {
            return true;
        }
    }
}

static bool uses_conventions(cli_mode mode) {
    return mode == CLI_MODE_SEGMENTS || mode == CLI_MODE_FTS || mode == CLI_MODE_EXPLAIN || mode == CLI_MODE_SIGNATURE;
}

static bool parse_args(int argc, char **argv, cli_args *out) {
    *out = (cli_args){.mode = CLI_MODE_SEGMENTS};
    bool has_mode = false;
    for (int a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--conventions") == 0 && a + 1 < argc) {
            out->chooses = true;
            if (!add_conventions(argv[++a], &out->chosen)) {
                return false;
            }
            continue;
        }
        const char *flag = strcmp(argv[a], "-h") == 0 ? "--help" : argv[a];
        size_t m = 0;
        while (m < sizeof MODES / sizeof MODES[0] && strcmp(flag, MODES[m].flag) != 0) {
            m++;
        }
        if (m == sizeof MODES / sizeof MODES[0] || has_mode) {
            print_usage(stderr, argv[0]);
            return false;
        }
        out->mode = MODES[m].mode;
        has_mode = true;
    }
    if (out->chooses && !uses_conventions(out->mode)) {
        fputs("fold-cli: --conventions has no effect in this mode\n", stderr);
        return false;
    }
    return true;
}

static int report_failure(const char *function, fold_status status) {
    fprintf(stderr, "fold-cli: %s failed (%d)\n", function, (int)status);
    return 1;
}

static int list_conventions(void) {
    for (size_t i = 0; i < fold_convention_count(NULL); i++) {
        fold_convention c;
        fold_status st = fold_convention_at(NULL, i, &c);
        if (st != FOLD_OK) {
            return report_failure("fold_convention_at", st);
        }
        printf("%-20.*s %s%.*s [%.*s]\n", (int)c.name_len, c.name, c.is_expansion ? "expansion: " : "",
               (int)c.summary_len, c.summary, (int)c.languages_len, c.languages);
    }
    return 0;
}

static void print_convention_names(const fold_convention_set *used) {
    const char *separator = "";
    for (size_t i = 0; i < fold_convention_count(NULL); i++) {
        fold_convention c;
        if (fold_convention_at(NULL, i, &c) == FOLD_OK && fold_conventions_has(used, c.id)) {
            printf("%s%.*s", separator, (int)c.name_len, c.name);
            separator = ", ";
        }
    }
    if (*separator == '\0') {
        fputs("primary", stdout);
    }
}

/* Offset just past the scalar at pos. */
static size_t next_scalar(const char *text, size_t len, size_t pos) {
    do {
        pos++;
    } while (pos < len && ((unsigned char)text[pos] & 0xC0u) == 0x80u);
    return pos;
}

/* The characters that changed and what each became, such as M>m ü>ue. */
static void print_changes(const char *line, size_t len, const fold_result *reading) {
    size_t pos = 0;
    for (size_t i = 0; i < reading->src_index_len;) {
        size_t begin = pos;
        uint32_t index = reading->src_index[i];
        for (; i < reading->src_index_len && reading->src_index[i] == index; i++) {
            pos = next_scalar(reading->text, reading->text_len, pos);
        }
        size_t src = 0;
        for (uint32_t k = 0; k < index && src < len; k++) {
            src = next_scalar(line, len, src);
        }
        size_t src_len = src < len ? next_scalar(line, len, src) - src : 0;
        if (src_len != pos - begin || memcmp(line + src, reading->text + begin, src_len) != 0) {
            printf(" %.*s>%.*s", (int)src_len, line + src, (int)(pos - begin), reading->text + begin);
        }
    }
}

static int explain_line(const char *line, size_t len, const fold_options *options) {
    fold_all_result all = {0};
    fold_status st = fold_all(NULL, NULL, line, len, options, &all);
    if (st != FOLD_OK) {
        return report_failure("fold_all", st);
    }
    printf("%.*s\n", (int)len, line);
    for (size_t i = 0; i < all.count; i++) {
        const fold_result *reading = &all.items[i];
        printf("  %.*s  (", (int)reading->text_len, reading->text);
        print_convention_names(&reading->conventions);
        putchar(')');
        print_changes(line, len, reading);
        putchar('\n');
    }
    fold_all_free(NULL, &all);
    return 0;
}

static bool read_stdin_line(FILE *fp, char **buf, size_t *cap, size_t *out_len) {
    size_t len = 0;
    int ch = 0;

    while ((ch = fgetc(fp)) != EOF) {
        if (len + 1 >= *cap) {
            size_t next_cap = (*cap == 0) ? 256u : (*cap * 2u);
            char *grown = realloc(*buf, next_cap);
            if (grown == NULL) {
                fprintf(stderr, "fold-cli: out of memory\n");
                exit(1);
            }
            *buf = grown;
            *cap = next_cap;
        }
        if (ch == '\n') {
            break;
        }
        (*buf)[len++] = (char)ch;
    }

    if (ch == EOF && len == 0) {
        return false;
    }
    if (len > 0 && (*buf)[len - 1] == '\r') {
        len--;
    }
    if (*buf != NULL) {
        (*buf)[len] = '\0';
    }
    *out_len = len;
    return true;
}

static int print_census(const char *line, size_t len) {
    fold_census_info info = {0};
    fold_status st = fold_census(NULL, NULL, line, len, &info);
    if (st != FOLD_OK) {
        return report_failure("fold_census", st);
    }
    printf("positions=%" PRIu32 " product=%" PRIu64 " variants=%" PRIu32 " capped=%s alternate_scalars=%zu\n",
           info.positions, info.product, info.variants, info.capped ? "true" : "false", info.alternate_scalars);
    return 0;
}

static int process_line(cli_mode mode, const fold_options *options, const char *line, size_t len) {
    if (mode == CLI_MODE_CENSUS) {
        return print_census(line, len);
    }
    if (mode == CLI_MODE_EXPLAIN) {
        return explain_line(line, len, options);
    }

    fold_result res = {0};
    fold_status st = FOLD_OK;
    if (mode == CLI_MODE_PRIMARY) {
        st = fold_text(NULL, NULL, line, len, &res);
    } else if (mode == CLI_MODE_FTS || mode == CLI_MODE_FTS_SURFACE) {
        uint32_t flags = mode == CLI_MODE_FTS ? FOLD_FTS_DEFAULT : FOLD_FTS_SURFACE_ONLY;
        st = fold_fts_tokens(NULL, NULL, line, len, flags, options, &res);
    } else {
        st = fold_segments(NULL, NULL, line, len, options, &res);
    }
    if (st != FOLD_OK) {
        return report_failure("fold", st);
    }
    if (res.text_len > 0) {
        fwrite(res.text, 1, res.text_len, stdout);
    }
    putchar('\n');
    fold_result_free(NULL, &res);
    return 0;
}

static void print_profile(void) {
    uint32_t flags = fold_tables_profile_flags(NULL);
    if ((flags & FOLD_PROFILE_FULL) != 0u) {
        puts("full");
    } else if ((flags & FOLD_PROFILE_UNLICENSE_CORE) != 0u) {
        puts("unlicense-core");
    } else {
        puts("unknown");
    }
}

int main(int argc, char **argv) {
    cli_args args;
    if (!parse_args(argc, argv, &args)) {
        return 2;
    }
    fold_options options = {.conventions = args.chooses ? &args.chosen : NULL};
    if (args.mode == CLI_MODE_HELP) {
        print_usage(stdout, argv[0]);
        return 0;
    }
    if (args.mode == CLI_MODE_LIST_CONVENTIONS) {
        return list_conventions();
    }
    if (args.mode == CLI_MODE_SIGNATURE) {
        printf("0x%016" PRIx64 "\n", fold_cache_signature(NULL, &options));
        return 0;
    }
    if (args.mode == CLI_MODE_PROFILE) {
        print_profile();
        return 0;
    }

    char *buf = NULL;
    size_t cap = 0;
    size_t len = 0;
    int rc = 0;
    while (rc == 0 && read_stdin_line(stdin, &buf, &cap, &len)) {
        rc = process_line(args.mode, &options, buf != NULL ? buf : "", len);
    }
    free(buf);
    return rc;
}
