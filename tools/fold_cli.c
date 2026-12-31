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
    CLI_MODE_TOKENS,
    CLI_MODE_TOKENS_SURFACE,
    CLI_MODE_GRAPH,
    CLI_MODE_EXPLAIN,
    CLI_MODE_CENSUS,
    CLI_MODE_SIGNATURE,
    CLI_MODE_PROFILE,
    CLI_MODE_LIST_CONVENTIONS,
    CLI_MODE_MATCH,
    CLI_MODE_HELP,
} cli_mode;

/* A name to match and the language it is written in. */
typedef struct cli_name {
    const char *language;
    const char *text;
} cli_name;

typedef struct cli_args {
    cli_mode mode;
    bool chooses;
    bool sound;
    fold_convention_set chosen;
    const char *kind; /* For the cutoffs of --match. */
    cli_name a;
    cli_name b;
} cli_args;

static const struct {
    const char *flag;
    cli_mode mode;
    const char *help;
} MODES[] = {
    {"--segments", CLI_MODE_SEGMENTS, "the primary fold and each reading, separated by U+001F (default)"},
    {"--primary", CLI_MODE_PRIMARY, "the primary fold"},
    {"--tokens", CLI_MODE_TOKENS, "each word to put in a search index, once"},
    {"--tokens-surface", CLI_MODE_TOKENS_SURFACE, "every word as written"},
    {"--graph", CLI_MODE_GRAPH,
     "every token: places it joins, source scalars, kinds, letters, conventions, style index"},
    {"--explain", CLI_MODE_EXPLAIN, "each reading with its conventions and the characters it changed"},
    {"--census", CLI_MODE_CENSUS, "how many Chinese readings the text has"},
    {"--list-conventions", CLI_MODE_LIST_CONVENTIONS, "every convention with its languages"},
    {"--signature", CLI_MODE_SIGNATURE, "the value to store beside saved output"},
    {"--profile", CLI_MODE_PROFILE, "the data profile"},
    {"--match", CLI_MODE_MATCH, "whether two names are likely one, and which parts belong together"},
    {"--help", CLI_MODE_HELP, "this text"},
};

static void print_usage(FILE *stream, const char *prog) {
    fprintf(stream, "usage: %s [MODE] [--sound] [--conventions NAME[,NAME]...] < lines\n", prog);
    fprintf(stream, "       %s --match people|places LANGUAGE NAME LANGUAGE NAME\n\n", prog);
    for (size_t i = 0; i < sizeof MODES / sizeof MODES[0]; i++) {
        fprintf(stream, "  %-19s %s\n", MODES[i].flag, MODES[i].help);
    }
    fputs("\n--sound adds approximate keys to --tokens or --graph.\n", stream);
    fputs("\nA NAME is a convention (latin-german) or a language (pt). Without --conventions, defaults apply.\n",
          stream);
    fputs("Use default,NAME to extend the defaults, all for every convention, or NAME[,NAME] for only those.\n",
          stream);
    fputs("\n--match takes the languages as codes such as ru and ja, and reads numbers such as XIV as letters.\n",
          stream);
}

static bool add_conventions(const char *names, fold_convention_set *set) {
    for (const char *name = names;; name++) {
        size_t len = strcspn(name, ",");
        if (len == 3 && memcmp(name, "all", 3) == 0) {
            *set = fold_conventions_all();
        } else if (len == 7 && memcmp(name, "default", 7) == 0) {
            fold_convention_set defaults = fold_conventions_default(NULL);
            for (size_t i = 0; i < sizeof set->bits / sizeof set->bits[0]; i++) {
                set->bits[i] |= defaults.bits[i];
            }
        } else if (fold_conventions_find(NULL, name, len, set) != FOLD_OK) {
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
    return mode == CLI_MODE_SEGMENTS || mode == CLI_MODE_TOKENS || mode == CLI_MODE_GRAPH || mode == CLI_MODE_EXPLAIN ||
           mode == CLI_MODE_SIGNATURE;
}

static bool parse_args(int argc, char **argv, cli_args *out) {
    *out = (cli_args){.mode = CLI_MODE_SEGMENTS};
    bool has_mode = false;
    for (int a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--sound") == 0) {
            out->sound = true;
            continue;
        }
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
        bool matches = m < sizeof MODES / sizeof MODES[0] && MODES[m].mode == CLI_MODE_MATCH;
        if (m == sizeof MODES / sizeof MODES[0] || has_mode || (matches && argc - a <= 5)) {
            print_usage(stderr, argv[0]);
            return false;
        }
        out->mode = MODES[m].mode;
        has_mode = true;
        if (matches) {
            out->kind = argv[a + 1];
            out->a = (cli_name){.language = argv[a + 2], .text = argv[a + 3]};
            out->b = (cli_name){.language = argv[a + 4], .text = argv[a + 5]};
            a += 5;
        }
    }
    if (out->sound && out->mode != CLI_MODE_TOKENS && out->mode != CLI_MODE_GRAPH) {
        fputs("fold-cli: --sound requires --tokens or --graph\n", stderr);
        return false;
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
        printf("%-20.*s %-7s %s%.*s", (int)c.name_len, c.name, c.is_default ? "default" : "opt-in",
               c.is_expansion ? "expansion: " : "", (int)c.summary_len, c.summary);
        if (c.languages_len != 0) {
            printf(" [%.*s]", (int)c.languages_len, c.languages);
        }
        putchar('\n');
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

/* Offset of a scalar by its number, or len past the end. */
static size_t scalar_offset(const char *text, size_t len, uint32_t number) {
    size_t pos = 0;
    for (uint32_t k = 0; k < number && pos < len; k++) {
        pos = next_scalar(text, len, pos);
    }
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
        size_t src = scalar_offset(line, len, index);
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

typedef struct token_ref {
    const char *letters;
    size_t len;
    size_t index;
} token_ref;

static int compare_letters(const void *a, const void *b) {
    const token_ref *x = a;
    const token_ref *y = b;
    size_t shorter = x->len < y->len ? x->len : y->len;
    int order = memcmp(x->letters, y->letters, shorter);
    if (order != 0 || x->len != y->len) {
        return order != 0 ? order : (x->len < y->len ? -1 : 1);
    }
    return x->index < y->index ? -1 : 1;
}

/* Print the letters of each token, separated by spaces. With once, a token that came before is left out. */
static bool print_tokens(const fold_token_list *list, bool once) {
    token_ref *refs = calloc(list->count + 1, sizeof *refs);
    bool *repeats = calloc(list->count + 1, sizeof *repeats);
    bool ok = refs != NULL && repeats != NULL;
    for (size_t i = 0; ok && i < list->count; i++) {
        refs[i] = (token_ref){.letters = list->text + list->items[i].text, .len = list->items[i].text_len, .index = i};
    }
    if (ok && once) {
        qsort(refs, list->count, sizeof *refs, compare_letters);
        for (size_t i = 1; i < list->count; i++) {
            repeats[refs[i].index] =
                refs[i].len == refs[i - 1].len && memcmp(refs[i].letters, refs[i - 1].letters, refs[i].len) == 0;
        }
    }
    for (size_t i = 0; ok && i < list->count; i++) {
        if (!repeats[i]) {
            printf("%s%.*s", i > 0 ? " " : "", (int)list->items[i].text_len, list->text + list->items[i].text);
        }
    }
    putchar('\n');
    free(refs);
    free(repeats);
    return ok;
}

static void print_graph(const fold_token_list *list) {
    static const char *const kinds[] = {"surface", "character", "fold",  "reading", "joined",
                                        "silent",  "unspaced",  "break", "sound"};
    for (size_t i = 0; i < list->count; i++) {
        const fold_token *token = &list->items[i];
        printf("%" PRIu32 "-%" PRIu32 "\t%" PRIu32 "-%" PRIu32 "\t", token->from, token->to, token->begin, token->end);
        const char *separator = "";
        for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
            if ((token->kind >> k & 1u) != 0u) {
                printf("%s%s", separator, kinds[k]);
                separator = ",";
            }
        }
        printf("\t%.*s", (int)token->text_len, list->text + token->text);
        fold_convention_set used = fold_token_conventions(list, token);
        if (!fold_conventions_is_empty(&used)) {
            putchar('\t');
            print_convention_names(&used);
        }
        printf("\tstyle=%" PRIu32 "\n", token->styles);
    }
    if (!list->complete) {
        puts("(more spellings than listed)");
    }
}

static int tokens_of_line(const cli_args *args, const fold_options *options, const char *line, size_t len) {
    cli_mode mode = args->mode;
    uint32_t kinds = FOLD_TOKENS_INDEX;
    if (mode == CLI_MODE_TOKENS_SURFACE) {
        kinds = FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED;
    } else if (mode == CLI_MODE_GRAPH) {
        kinds = FOLD_TOKENS_INDEX | FOLD_TOKEN_SURFACE | FOLD_TOKEN_SILENT;
    }
    if (args->sound) {
        kinds |= FOLD_TOKEN_SOUND;
    }
    fold_token_list list = {0};
    fold_status st = fold_tokens(NULL, NULL, line, len, kinds, options, &list);
    if (st != FOLD_OK) {
        return report_failure("fold_tokens", st);
    }
    bool ok = true;
    if (mode == CLI_MODE_GRAPH) {
        print_graph(&list);
    } else {
        ok = print_tokens(&list, mode == CLI_MODE_TOKENS);
    }
    fold_tokens_free(NULL, &list);
    return ok ? 0 : report_failure("printing", FOLD_NO_MEMORY);
}

static int process_line(const cli_args *args, const fold_options *options, const char *line, size_t len) {
    cli_mode mode = args->mode;
    if (mode == CLI_MODE_CENSUS) {
        return print_census(line, len);
    }
    if (mode == CLI_MODE_EXPLAIN) {
        return explain_line(line, len, options);
    }

    if (mode == CLI_MODE_TOKENS || mode == CLI_MODE_TOKENS_SURFACE || mode == CLI_MODE_GRAPH) {
        return tokens_of_line(args, options, line, len);
    }

    fold_result res = {0};
    fold_status st = FOLD_OK;
    if (mode == CLI_MODE_PRIMARY) {
        st = fold_text(NULL, NULL, line, len, &res);
    } else {
        st = fold_segments(NULL, NULL, line, len, options, NULL, &res);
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

static void print_scalars(const char *text, uint32_t begin, uint32_t end) {
    size_t len = strlen(text);
    size_t from = scalar_offset(text, len, begin);
    printf("%.*s", (int)(scalar_offset(text, len, end) - from), text + from);
}

static bool within(const fold_match_part *link, const fold_match_part *word) {
    return link->a_begin >= word->a_begin && link->a_end <= word->a_end && link->b_begin >= word->b_begin &&
           link->b_end <= word->b_end;
}

static bool overlap(uint32_t begin, uint32_t end, uint32_t other_begin, uint32_t other_end) {
    return begin < other_end && other_begin < end;
}

/* The links of a word from number k on, such as Ш>Sh, with those that share a character as one. Thai writes some vowels
 * before the letter they follow, so a link can stand left of the last one. Returns the next k. */
static size_t print_links(const cli_args *args, const fold_match_detail *detail, const fold_match_part *word,
                          size_t k) {
    while (k < detail->link_count && within(&detail->links[k], word)) {
        fold_match_part group = detail->links[k++];
        for (; k < detail->link_count && within(&detail->links[k], word); k++) {
            const fold_match_part *next = &detail->links[k];
            if (!overlap(next->a_begin, next->a_end, group.a_begin, group.a_end) &&
                !overlap(next->b_begin, next->b_end, group.b_begin, group.b_end)) {
                break;
            }
            group.a_begin = next->a_begin < group.a_begin ? next->a_begin : group.a_begin;
            group.b_begin = next->b_begin < group.b_begin ? next->b_begin : group.b_begin;
            group.a_end = next->a_end > group.a_end ? next->a_end : group.a_end;
            group.b_end = next->b_end > group.b_end ? next->b_end : group.b_end;
        }
        putchar(' ');
        print_scalars(args->a.text, group.a_begin, group.a_end);
        putchar('>');
        print_scalars(args->b.text, group.b_begin, group.b_end);
    }
    return k;
}

/* The answer, then each pair of words with its evidence and the letters that spell the same sound. */
static void print_match(const cli_args *args, const fold_match_cutoffs *cutoffs, const fold_match_detail *detail) {
    static const char *const answers[] = {
        [FOLD_ANSWER_NO_MATCH] = "no match",
        [FOLD_ANSWER_REVIEW] = "review",
        [FOLD_ANSWER_MATCH] = "match",
    };
    fold_match_answer answer = fold_match_decide(&detail->match, cutoffs, 0, 0);
    printf("%s", answers[answer.answer]);
    if ((answer.reasons & FOLD_REASON_NO_READING) != 0u) {
        puts(": a name could not be read");
        return;
    }
    printf(": score %" PRId32 ", review above %" PRId32 ", match above %" PRId32 "%s\n", answer.score, cutoffs->review,
           cutoffs->match, (answer.reasons & FOLD_REASON_INCOMPLETE) != 0u ? ", not fully read" : "");
    size_t k = 0;
    for (size_t i = 0; i < detail->word_count; i++) {
        const fold_match_part *word = &detail->words[i];
        fputs("  ", stdout);
        print_scalars(args->a.text, word->a_begin, word->a_end);
        fputs(" = ", stdout);
        print_scalars(args->b.text, word->b_begin, word->b_end);
        printf("  %+" PRId32 " ", word->evidence);
        k = print_links(args, detail, word, k);
        putchar('\n');
    }
}

static fold_status prepare_name(const fold_links *links, const cli_name *name, fold_match_name **out) {
    return fold_match_prepare_text(links, NULL, NULL, name->language, strlen(name->language), name->text,
                                   strlen(name->text), out);
}

/* Whether a name can be compared, by its language or by the general row. Without its language, say which ones have
 * links of their own. */
static bool takes_language(const fold_links *links, const char *language) {
    uint32_t number;
    if (fold_links_language(links, language, strlen(language), &number) == FOLD_OK) {
        return true;
    }
    fold_match_name *probe = NULL;
    const cli_name name = {.language = language, .text = "a"};
    bool taken = prepare_name(links, &name, &probe) == FOLD_OK;
    fold_match_free(NULL, probe);
    fprintf(stderr,
            taken ? "fold-cli: comparing '%s' by the general row, because the links only know"
                  : "fold-cli: --match has no language '%s', and the links only know",
            language);
    for (int i = 0; i < 26 * 26; i++) {
        const char code[] = {(char)('a' + i / 26), (char)('a' + i % 26), '\0'};
        if (fold_links_language(links, code, 2, &number) == FOLD_OK) {
            fprintf(stderr, " %s", code);
        }
    }
    fputc('\n', stderr);
    return taken;
}

static int match_names(const cli_args *args) {
    size_t size;
    const unsigned char *data = fold_links_data(&size);
    const fold_links *links = NULL;
    fold_match_cutoffs cutoffs;
    fold_match_name *a = NULL;
    fold_match_name *b = NULL;
    fold_match_detail detail;
    void *storage = malloc(fold_links_storage_size());
    int rc = 2;
    fold_status st = fold_links_from_memory(data, size, storage, fold_links_storage_size(), &links);
    if (st != FOLD_OK) {
        rc = report_failure("fold_links_from_memory", st);
    } else if (fold_links_cutoffs(links, args->kind, strlen(args->kind), &cutoffs) != FOLD_OK) {
        fprintf(stderr, "fold-cli: --match compares people or places, not '%s'\n", args->kind);
    } else if (takes_language(links, args->a.language) && takes_language(links, args->b.language)) {
        st = prepare_name(links, &args->a, &a);
        st = st == FOLD_OK ? prepare_name(links, &args->b, &b) : st;
        st = st == FOLD_OK ? fold_match_explain(NULL, a, b, &detail) : st;
        if (st == FOLD_OK) {
            print_match(args, &cutoffs, &detail);
            fold_match_detail_free(NULL, &detail);
        }
        rc = st == FOLD_OK ? 0 : report_failure("matching", st);
    }
    fold_match_free(NULL, a);
    fold_match_free(NULL, b);
    free(storage);
    return rc;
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
    if (args.mode == CLI_MODE_MATCH) {
        return match_names(&args);
    }

    char *buf = NULL;
    size_t cap = 0;
    size_t len = 0;
    int rc = 0;
    while (rc == 0 && read_stdin_line(stdin, &buf, &cap, &len)) {
        rc = process_line(&args, &options, buf != NULL ? buf : "", len);
    }
    free(buf);
    return rc;
}
