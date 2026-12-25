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
    CLI_MODE_PRIMARY = 1,
    CLI_MODE_FTS = 2,
    CLI_MODE_FTS_SURFACE = 3,
    CLI_MODE_CENSUS = 4,
    CLI_MODE_SIGNATURE = 5,
    CLI_MODE_PROFILE = 6,
} cli_mode;

static void print_usage(FILE *stream, const char *prog) {
    fprintf(stream, "usage: %s [--segments | --primary | --fts | --fts-surface | --census | --signature | --profile]\n",
            prog);
}

static bool parse_mode(int argc, char **argv, cli_mode *out_mode, bool *out_help) {
    *out_mode = CLI_MODE_SEGMENTS;
    *out_help = false;
    if (argc <= 1) {
        return true;
    }
    if (argc > 2) {
        return false;
    }

    const char *arg = argv[1];
    if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
        *out_help = true;
        return true;
    }
    if (strcmp(arg, "--segments") == 0) {
        *out_mode = CLI_MODE_SEGMENTS;
        return true;
    }
    if (strcmp(arg, "--primary") == 0) {
        *out_mode = CLI_MODE_PRIMARY;
        return true;
    }
    if (strcmp(arg, "--fts") == 0) {
        *out_mode = CLI_MODE_FTS;
        return true;
    }
    if (strcmp(arg, "--fts-surface") == 0) {
        *out_mode = CLI_MODE_FTS_SURFACE;
        return true;
    }
    if (strcmp(arg, "--census") == 0) {
        *out_mode = CLI_MODE_CENSUS;
        return true;
    }
    if (strcmp(arg, "--signature") == 0) {
        *out_mode = CLI_MODE_SIGNATURE;
        return true;
    }
    if (strcmp(arg, "--profile") == 0) {
        *out_mode = CLI_MODE_PROFILE;
        return true;
    }
    return false;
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

static int process_line(cli_mode mode, const char *line, size_t len) {
    if (mode == CLI_MODE_CENSUS) {
        fold_census_info info = {0};
        fold_status st = fold_census(NULL, NULL, line, len, &info);
        if (st != FOLD_OK) {
            fprintf(stderr, "fold-cli: fold_census failed (%d)\n", (int)st);
            return 1;
        }
        printf("positions=%" PRIu32 " product=%" PRIu64 " variants=%" PRIu32 " capped=%s alternate_scalars=%zu\n",
               info.positions, info.product, info.variants, info.capped ? "true" : "false", info.alternate_scalars);
        return 0;
    }

    fold_result res = {0};
    fold_status st = FOLD_INVALID_ARGUMENT;
    switch (mode) {
    case CLI_MODE_SEGMENTS:
        st = fold_segments(NULL, NULL, line, len, &res);
        break;
    case CLI_MODE_PRIMARY:
        st = fold_text(NULL, NULL, line, len, &res);
        break;
    case CLI_MODE_FTS:
        st = fold_fts_tokens(NULL, NULL, line, len, FOLD_FTS_DEFAULT, &res);
        break;
    case CLI_MODE_FTS_SURFACE:
        st = fold_fts_tokens(NULL, NULL, line, len, FOLD_FTS_SURFACE_ONLY, &res);
        break;
    case CLI_MODE_CENSUS:
    case CLI_MODE_SIGNATURE:
    case CLI_MODE_PROFILE:
        break;
    }

    if (st != FOLD_OK) {
        fprintf(stderr, "fold-cli: fold failed (%d)\n", (int)st);
        return 1;
    }
    if (res.text_len > 0) {
        fwrite(res.text, 1, res.text_len, stdout);
    }
    putchar('\n');
    fold_result_free(NULL, &res);
    return 0;
}

int main(int argc, char **argv) {
    cli_mode mode = CLI_MODE_SEGMENTS;
    bool help = false;
    if (!parse_mode(argc, argv, &mode, &help)) {
        print_usage(stderr, argv[0]);
        return 2;
    }
    if (help) {
        print_usage(stdout, argv[0]);
        return 0;
    }

    if (mode == CLI_MODE_SIGNATURE) {
        printf("0x%08" PRIx32 "\n", fold_cache_signature(NULL));
        return 0;
    }
    if (mode == CLI_MODE_PROFILE) {
        uint32_t flags = fold_tables_profile_flags(NULL);
        if ((flags & FOLD_PROFILE_FULL) != 0u) {
            puts("full");
        } else if ((flags & FOLD_PROFILE_UNLICENSE_CORE) != 0u) {
            puts("unlicense-core");
        } else {
            puts("unknown");
        }
        return 0;
    }

    char *buf = NULL;
    size_t cap = 0;
    size_t len = 0;
    int rc = 0;
    while (read_stdin_line(stdin, &buf, &cap, &len)) {
        const char *line = (buf != NULL) ? buf : "";
        if (process_line(mode, line, len) != 0) {
            rc = 1;
            break;
        }
    }
    free(buf);
    return rc;
}
