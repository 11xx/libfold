/* Learn how likely each language spells 30 private classes, from names spelled in several languages. data/LINKS.md says
 * how, and what is in the files. Usage: learn_links FOLDER READER PROFILE SHRINK DIFFERENCE. */
#include "links_model.h"

#include <math.h>
#include <string.h>

enum {
    K = FOLD_LINK_CLASSES,
    MAX_LANGUAGES = 40,
    MAX_LETTERS = 40,
    ROUNDS = 6,
    GRID = MAX_LETTERS + 1,
    IMPOSSIBLE = -100000,
};

/* The first guess for each class. Learning moves away from it, so the classes have no names afterwards. */
static const char *const sounds[K] = {"a",  "e", "i", "o", "u", "y", "w",  "b",  "p", "f",  "v", "m", "n",  "t", "d",
                                      "th", "k", "g", "h", "s", "z", "sh", "ch", "j", "ts", "l", "r", "ng", "x", "ny"};

typedef struct reading {
    int letters;
    int one[MAX_LETTERS]; /* The spelling that begins at each letter, by its length, or -1. */
    int two[MAX_LETTERS];
    double background; /* Logarithm of its likelihood without the other name. */
} reading;

typedef struct name {
    const char *text;
    size_t text_len;
    int language;
    size_t count;
    reading *readings;
} name;

typedef struct pair {
    const name *a;
    const name *b;
} pair;

typedef struct language {
    char code[5];
    int spellings; /* With the empty one, which comes first. */
    int number[FOLD_LINK_CODES]; /* Of a spelling, or -1. */
    uint32_t codes[FOLD_LINK_CODES];
    double seen[FOLD_LINK_CODES];
    const char *guess[FOLD_LINK_CODES];
    float *weight; /* K for each spelling. */
    float *met;
    float *background;
} language;

typedef struct model {
    language languages[MAX_LANGUAGES];
    int count;
    float classes[K];
    double shrink;
    double difference;
} model;

/* What one pair of languages adds in a round. */
typedef struct tally {
    float *a;
    float *b;
    double classes[K];
} tally;

typedef struct text_line {
    const char *field[4];
    size_t len[4];
} text_line;

static double most(double a, double b) {
    return a > b ? a : b;
}

/* Split off the next line and its four fields. */
static bool next_line(const char **at, text_line *line) {
    if (**at == '\0') {
        return false;
    }
    for (size_t i = 0; i < 4; i++) {
        line->field[i] = *at;
        line->len[i] = strcspn(*at, "\t\n");
        *at += line->len[i];
        if (**at != (i < 3 ? '\t' : '\n')) {
            fail("a line has not four fields", line->field[0]);
        }
        ++*at;
    }
    return true;
}

static uint32_t code_at(const char *text, size_t len) {
    return fold_internal_link_code(fold_internal_link_symbol(text[0]),
                                   len > 1 ? fold_internal_link_symbol(text[1]) : 0u);
}

static void read_vocabulary(model *m, const char *text) {
    for (text_line line; next_line(&text, &line);) {
        language *l = m->count > 0 ? &m->languages[m->count - 1] : NULL;
        if (l == NULL || strlen(l->code) != line.len[0] || memcmp(l->code, line.field[0], line.len[0]) != 0) {
            if (m->count == MAX_LANGUAGES || line.len[0] > 4) {
                fail("too many languages or a long code", "vocab.R");
            }
            l = &m->languages[m->count++];
            memcpy(l->code, line.field[0], line.len[0]);
            memset(l->number, -1, sizeof l->number);
            l->number[0] = 0;
            l->spellings = 1;
        }
        uint32_t code = line.len[1] > 0 && line.len[1] <= 2 ? code_at(line.field[1], line.len[1]) : 0u;
        if (code == 0 || l->number[code] >= 0) {
            fail("a spelling is not one or two letters, or listed twice", line.field[1]);
        }
        l->number[code] = l->spellings;
        l->codes[l->spellings] = code;
        l->seen[l->spellings] = strtod(line.field[3], NULL);
        l->guess[l->spellings++] = line.field[2];
    }
}

static void first_guess(model *m) {
    for (int k = 0; k < K; k++) {
        m->classes[k] = 1.0f / K;
    }
    for (int i = 0; i < m->count; i++) {
        language *l = &m->languages[i];
        l->weight = get((size_t)l->spellings * K, sizeof *l->weight);
        l->met = get((size_t)l->spellings * K, sizeof *l->met);
        l->background = get((size_t)l->spellings, sizeof *l->background);
        for (int k = 0; k < K; k++) {
            double total = 0;
            for (int x = 1; x < l->spellings; x++) {
                size_t len = strcspn(l->guess[x], "\t");
                bool same = len == strlen(sounds[k]) && memcmp(l->guess[x], sounds[k], len) == 0;
                float near = l->guess[x][0] == sounds[k][0] ? 0.05f : 0.001f;
                l->weight[x * K + k] = (float)((double)(same ? 1.0f : near) * (l->seen[x] + 1));
                total += (double)l->weight[x * K + k];
            }
            for (int x = 1; x < l->spellings; x++) {
                l->weight[x * K + k] = (float)((double)l->weight[x * K + k] * (0.9 / total));
            }
            l->weight[k] = 0.1f;
        }
    }
}

static bool read_reading(const language *l, const char *text, size_t len, reading *r) {
    char letters[MAX_LETTERS];
    for (size_t i = 0; i < len; i++) {
        if (text[i] != ' ') {
            if (r->letters == MAX_LETTERS) {
                return false;
            }
            letters[r->letters++] = text[i];
        }
    }
    for (int i = 0; i < r->letters; i++) {
        r->one[i] = l->number[code_at(&letters[i], 1)];
        r->two[i] = i + 1 < r->letters ? l->number[code_at(&letters[i], 2)] : -1;
    }
    return r->letters > 0;
}

static size_t read_names(const model *m, const char *text, name **out, size_t **items, size_t *item_count) {
    size_t lines = 0;
    for (const char *at = text; (at = strchr(at, '\n')) != NULL; at++) {
        lines++;
    }
    name *names = *out = get(lines, sizeof *names);
    size_t *starts = *items = get(lines + 1, sizeof *starts);
    const char *last = "";
    size_t last_len = 0;
    size_t count = 0;
    for (text_line line; next_line(&text, &line);) {
        if (line.len[0] != last_len || memcmp(last, line.field[0], last_len) != 0) {
            starts[(*item_count)++] = count;
            last = line.field[0];
            last_len = line.len[0];
        }
        name *n = &names[count++];
        *n = (name){.text = line.field[3], .text_len = line.len[3], .language = -1};
        for (int i = 0; i < m->count; i++) {
            const char *code = m->languages[i].code;
            if (strlen(code) == line.len[2] && memcmp(code, line.field[2], line.len[2]) == 0) {
                n->language = i;
            }
        }
        if (n->language < 0) {
            fail("a language has no spellings", line.field[2]);
        }
        size_t readings = 1;
        for (size_t i = 0; i < n->text_len; i++) {
            readings += n->text[i] == '|';
        }
        n->readings = get(readings, sizeof *n->readings);
        for (const char *at = n->text; at <= n->text + n->text_len;) {
            size_t len = strcspn(at, "|\n");
            reading r = {0};
            if (read_reading(&m->languages[n->language], at, len, &r)) {
                n->readings[n->count++] = r;
            }
            at += len + 1;
        }
    }
    starts[*item_count] = count;
    return count;
}

/* Every two spellings of an item, by the pair of their languages. pairs has a list for each, first the lower one. */
static void pair_names(const model *m, const name *names, const size_t *starts, size_t items, pair **pairs,
                       size_t *counts) {
    for (int fill = 0; fill < 2; fill++) {
        if (fill) {
            for (int ab = 0; ab < m->count * m->count; ab++) {
                pairs[ab] = get(counts[ab], sizeof(pair));
                counts[ab] = 0;
            }
        }
        for (size_t item = 0; item < items; item++) {
            for (size_t i = starts[item]; i < starts[item + 1]; i++) {
                for (size_t j = i + 1; j < starts[item + 1]; j++) {
                    const name *a = names[i].language <= names[j].language ? &names[i] : &names[j];
                    const name *b = a == &names[i] ? &names[j] : &names[i];
                    if (a->text_len == b->text_len && memcmp(a->text, b->text, a->text_len) == 0) {
                        continue;
                    }
                    int ab = a->language * m->count + b->language;
                    if (fill) {
                        pairs[ab][counts[ab]] = (pair){a, b};
                    }
                    counts[ab]++;
                }
            }
        }
    }
}

static void learn_background(const model *m, language *l) {
    double total = 0;
    for (int x = 1; x < l->spellings; x++) {
        float sum = 0;
        for (int k = 0; k < K; k++) {
            sum += m->classes[k] * l->weight[x * K + k];
        }
        l->background[x] = sum;
        total += (double)sum;
    }
    for (int x = 0; x < l->spellings; x++) {
        l->background[x] = (float)most((double)l->background[x] / total, 1e-6);
    }
}

static double background_of(const language *l, const reading *r) {
    double f[GRID] = {1};
    for (int i = 1; i <= r->letters; i++) {
        f[i] = f[i - 1] * (r->one[i - 1] < 0 ? 1e-6 : (double)l->background[r->one[i - 1]]);
        if (i > 1 && r->two[i - 2] >= 0) {
            f[i] += f[i - 2] * (double)l->background[r->two[i - 2]];
        }
    }
    return log(most(f[r->letters], 1e-300));
}

/* How likely two spellings meet in any class. */
static float *joint_table(const model *m, const language *a, const language *b) {
    size_t width = (size_t)b->spellings;
    float *table = get((size_t)a->spellings * width, sizeof *table);
    for (int k = 0; k < K; k++) {
        for (int x = 0; x < a->spellings; x++) {
            float weight = m->classes[k] * a->weight[x * K + k];
            if (weight >= 1e-9f) {
                float *row = &table[(size_t)x * width];
                for (size_t y = 0; y < width; y++) {
                    row[y] += weight * b->weight[y * K + (size_t)k];
                }
            }
        }
    }
    float rest = 1 - table[0];
    for (size_t i = 0; i < (size_t)a->spellings * width; i++) {
        float value = table[i] / rest;
        table[i] = value > 1e-9f ? value : 1e-9f;
    }
    table[0] = 0;
    return table;
}

/* The spelling of so many letters that ends before a place. */
static int spelling_before(const reading *r, int end, int len) {
    if (len == 0) {
        return 0;
    }
    return len == 1 ? r->one[end - 1] : r->two[end - 2];
}

typedef double grid[GRID][GRID];

/* The likelihood of every beginning of both readings, over all ways to line them up. */
static double forward(const reading *a, const reading *b, const float *table, size_t width, grid f) {
    for (int i = 0; i <= a->letters; i++) {
        for (int j = 0; j <= b->letters; j++) {
            double sum = i == 0 && j == 0 ? 1 : 0;
            for (int d = 0; d <= 2 && d <= i; d++) {
                int x = spelling_before(a, i, d);
                for (int e = 0; x >= 0 && e <= 2 && e <= j; e++) {
                    int y = spelling_before(b, j, e);
                    if (y >= 0 && d + e > 0) {
                        sum += f[i - d][j - e] * (double)table[(size_t)x * width + (size_t)y];
                    }
                }
            }
            f[i][j] = sum;
        }
    }
    return f[a->letters][b->letters];
}

/* Add how often each two spellings met, given that the two readings belong together. */
static void count_meetings(const reading *a, const reading *b, const float *table, size_t width, double weight,
                           double *met) {
    grid f;
    grid g = {{0}};
    double total = forward(a, b, table, width, f);
    if (total <= 0) {
        return;
    }
    g[a->letters][b->letters] = 1;
    for (int i = a->letters; i >= 0; i--) {
        for (int j = b->letters; j >= 0; j--) {
            for (int d = 0; g[i][j] != 0 && d <= 2 && d <= i; d++) {
                int x = spelling_before(a, i, d);
                for (int e = 0; x >= 0 && e <= 2 && e <= j; e++) {
                    int y = spelling_before(b, j, e);
                    if (y < 0 || d + e == 0) {
                        continue;
                    }
                    size_t cell = (size_t)x * width + (size_t)y;
                    double likely = (double)table[cell];
                    if (f[i - d][j - e] > 0) {
                        met[cell] += weight * f[i - d][j - e] * likely * g[i][j] / total;
                    }
                    g[i - d][j - e] += likely * g[i][j];
                }
            }
        }
    }
}

/* Take the best readings of each pair, count what met, and share every meeting out among the classes. */
static tally tally_pairs(const model *m, const pair *pairs, size_t count) {
    const language *a = &m->languages[pairs[0].a->language];
    const language *b = &m->languages[pairs[0].b->language];
    size_t width = (size_t)b->spellings;
    tally t = {
        .a = get((size_t)a->spellings * K, sizeof(float)),
        .b = get(width * K, sizeof(float)),
    };
    float *table = joint_table(m, a, b);
    double *met = get((size_t)a->spellings * width, sizeof *met);
    for (size_t p = 0; p < count; p++) {
        double best = -1e9;
        const reading *x = NULL;
        const reading *y = NULL;
        for (size_t i = 0; i < pairs[p].a->count; i++) {
            for (size_t j = 0; j < pairs[p].b->count; j++) {
                const reading *r = &pairs[p].a->readings[i];
                const reading *s = &pairs[p].b->readings[j];
                grid f;
                double score = log(most(forward(r, s, table, width, f), 1e-300)) - r->background - s->background;
                if (score > best) {
                    best = score;
                    x = r;
                    y = s;
                }
            }
        }
        /* A translated name says nothing about sounds. */
        double weight = 1 / (1 + exp(-(best - 4)));
        if (x != NULL && y != NULL && weight >= .01) {
            count_meetings(x, y, table, width, weight, met);
        }
    }
    for (size_t i = 0; i < (size_t)a->spellings * width; i++) {
        float *of_a = &a->weight[i / width * K];
        float *of_b = &b->weight[i % width * K];
        float share[K];
        float total = 0;
        for (int k = 0; met[i] >= 1e-4 && k < K; k++) {
            share[k] = m->classes[k] * of_a[k] * of_b[k];
            total += share[k];
        }
        for (int k = 0; total > 0 && k < K; k++) {
            float part = (float)(met[i] * (double)share[k] / (double)total);
            t.a[i / width * K + (size_t)k] += part;
            t.b[i % width * K + (size_t)k] += part;
            t.classes[k] += (double)part;
        }
    }
    free(table);
    free(met);
    return t;
}

/* Smooth a language with what it was before and a little of everything. */
static void renew_alone(language *l) {
    for (int k = 0; k < K; k++) {
        double total = 0;
        for (int x = 0; x < l->spellings; x++) {
            total += (double)l->met[x * K + k];
        }
        for (int x = 0; x < l->spellings; x++) {
            float *w = &l->weight[x * K + k];
            *w =
                (float)(((double)l->met[x * K + k] + (double)(20 * *w) * .95 + 20 * .05 / l->spellings) / (total + 20));
        }
    }
}

/* A class that nothing met in has no table of its own, so every spelling counts alike there. */
static double share_of(double met, double total) {
    return (total > 0 ? met / total : 0) + 1e-6;
}

/* Pull every language toward all languages together. */
static void renew_together(model *m) {
    double (*all)[K] = get(FOLD_LINK_CODES, sizeof *all);
    double totals[K] = {0};
    for (int i = 0; i < m->count; i++) {
        const language *l = &m->languages[i];
        for (int x = 0; x < l->spellings; x++) {
            for (int k = 0; k < K; k++) {
                all[l->codes[x]][k] += (double)l->met[x * K + k];
                totals[k] += (double)l->met[x * K + k];
            }
        }
    }
    for (int i = 0; i < m->count; i++) {
        language *l = &m->languages[i];
        for (int k = 0; k < K; k++) {
            double met = 0;
            double shared = 0;
            for (int x = 0; x < l->spellings; x++) {
                met += (double)l->met[x * K + k];
                shared += share_of(all[l->codes[x]][k], totals[k]);
            }
            double sum = 0;
            for (int x = 0; x < l->spellings; x++) {
                double common = share_of(all[l->codes[x]][k], totals[k]) / shared;
                double value = ((double)l->met[x * K + k] + m->shrink * common) / (met + m->shrink);
                value = fabs(value - common) < m->difference ? common : value;
                l->weight[x * K + k] = (float)value;
                sum += value;
            }
            for (int x = 0; x < l->spellings; x++) {
                l->weight[x * K + k] = (float)((double)l->weight[x * K + k] / sum);
            }
        }
    }
    free(all);
}

static void learn_round(model *m, name *names, size_t count, pair *const *pairs, const size_t *counts, int round) {
    for (int i = 0; i < m->count; i++) {
        learn_background(m, &m->languages[i]);
        memset(m->languages[i].met, 0, (size_t)m->languages[i].spellings * K * sizeof(float));
    }
    for (size_t i = 0; i < count; i++) {
        for (size_t j = 0; j < names[i].count; j++) {
            names[i].readings[j].background = background_of(&m->languages[names[i].language], &names[i].readings[j]);
        }
    }
    int total = m->count * m->count;
    tally *tallies = get((size_t)total, sizeof *tallies);
#pragma omp parallel for schedule(dynamic)
    for (int ab = 0; ab < total; ab++) {
        if (counts[ab] > 0) {
            tallies[ab] = tally_pairs(m, pairs[ab], counts[ab]);
        }
    }
    double classes[K] = {0};
    for (int ab = 0; ab < total; ab++) {
        language *a = &m->languages[ab / m->count];
        language *b = &m->languages[ab % m->count];
        for (int i = 0; tallies[ab].a != NULL && i < a->spellings * K; i++) {
            a->met[i] += tallies[ab].a[i];
        }
        for (int i = 0; tallies[ab].b != NULL && i < b->spellings * K; i++) {
            b->met[i] += tallies[ab].b[i];
        }
        for (int k = 0; k < K; k++) {
            classes[k] += tallies[ab].classes[k];
        }
        free(tallies[ab].a);
        free(tallies[ab].b);
    }
    free(tallies);
    double sum = 0;
    for (int k = 0; k < K; k++) {
        sum += classes[k] + 1;
    }
    for (int k = 0; k < K; k++) {
        m->classes[k] = (float)((classes[k] + 1) / sum);
    }
    /* The first round has only the guess behind it, too little to pull languages together. */
    if (m->shrink > 0 && round > 0) {
        renew_together(m);
        return;
    }
    for (int i = 0; i < m->count; i++) {
        renew_alone(&m->languages[i]);
    }
}

static FILE *create(const char *folder, const char *before, const char *profile, const char *after) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/%s%s%s", folder, before, profile, after);
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        fail("cannot write", path);
    }
    return f;
}

static void write_all(FILE *f, const void *data, size_t size, size_t count) {
    if (fwrite(data, size, count, f) != count) {
        fail("cannot write", "the disk may be full");
    }
}

/* The whole costs that make_links has to reproduce, in sixteenths. */
static void write_costs(const model *m, FILE *f) {
    for (int ab = 0; ab < m->count * m->count; ab++) {
        const language *a = &m->languages[ab / m->count];
        const language *b = &m->languages[ab % m->count];
        if (a > b) {
            continue;
        }
        int32_t *row = get((size_t)b->spellings, sizeof *row);
        for (int x = 0; x < a->spellings; x++) {
            for (int y = 0; y < b->spellings; y++) {
                float likely = 1e-9f;
                for (int k = 0; k < K; k++) {
                    float in_class = m->classes[k] * a->weight[x * K + k] * b->weight[y * K + k];
                    likely = in_class > likely ? in_class : likely;
                }
                row[y] = x + y == 0 ? IMPOSSIBLE : (int32_t)lround((double)logf(likely) * 16);
            }
            write_all(f, row, sizeof *row, (size_t)b->spellings);
        }
        free(row);
    }
}

static void write_model(model *m, const char *folder, const char *profile) {
    FILE *fit = create(folder, "fit.", profile, "");
    FILE *background = create(folder, "", profile, ".background");
    FILE *costs = create(folder, "", profile, ".costs");
    for (int i = 0; i < m->count; i++) {
        language *l = &m->languages[i];
        learn_background(m, l);
        write_all(fit, l->weight, sizeof(float), (size_t)l->spellings * K);
        for (int x = 0; x < l->spellings; x++) {
            int32_t cost = x == 0 ? 0 : (int32_t)lroundf(16 * logf(l->background[x]));
            write_all(background, &cost, sizeof cost, 1);
        }
    }
    write_all(fit, m->classes, sizeof(float), K);
    write_costs(m, costs);
    if (fclose(fit) != 0 || fclose(background) != 0 || fclose(costs) != 0) {
        fail("cannot write", folder);
    }
}

int main(int argc, char **argv) {
    if (argc != 6) {
        fprintf(stderr, "usage: %s FOLDER READER PROFILE SHRINK DIFFERENCE\n", argv[0]);
        return 2;
    }
    model *m = get(1, sizeof *m);
    m->shrink = strtod(argv[4], NULL);
    m->difference = strtod(argv[5], NULL);
    read_vocabulary(m, (const char *)read_profile_file(argv[1], "vocab.", argv[2], "").data);
    first_guess(m);
    name *names;
    size_t *starts;
    size_t items = 0;
    size_t count =
        read_names(m, (const char *)read_profile_file(argv[1], "strings.", argv[2], "").data, &names, &starts, &items);
    pair **pairs = get((size_t)(m->count * m->count), sizeof *pairs);
    size_t *counts = get((size_t)(m->count * m->count), sizeof *counts);
    pair_names(m, names, starts, items, pairs, counts);
    printf("%s: %zu names of %zu items\n", argv[3], count, items);
    for (int round = 0; round < ROUNDS; round++) {
        learn_round(m, names, count, pairs, counts, round);
    }
    write_model(m, argv[1], argv[3]);
    return 0;
}
