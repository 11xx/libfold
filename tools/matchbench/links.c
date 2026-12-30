/* The comparison every reading system shares in the match test: learned links between spelling groups of 0 to 2
 * letters, one table per language onto private classes, scored in whole sixteenths of a bit. Test code only. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    LETTERS = 26,
    GROUPS = 1 + LETTERS + LETTERS * LETTERS,
    CLASSES = 30,
    CHUNKS = 16,
    MAX_LEN = 48,
    MAX_WORDS = 6,
    UNIT = 16,
    LOW = -(1 << 24),
};

/* Every spelling of the test. A reading is letters 0 to 25, with LETTERS between words. */
typedef struct texts {
    const uint8_t *letters;
    const int32_t *reading_start; /* reading_count + 1 offsets into letters */
    const int32_t *text_start; /* text_count + 1 offsets into the readings */
    const int32_t *text_language;
    const int32_t *reading_cost; /* sixteenths of a bit against each reading, from how seldom its kind is right */
} texts;

/* How a text with several readings is compared. */
typedef struct policy {
    int32_t shared_background; /* subtract the best background of all readings, not that of the one compared */
    int32_t reading_cost; /* sixteenths of a bit for each doubling of the number of reading pairs */
    int32_t words; /* also pair words in any order */
    int32_t max_readings;
} policy;

/* A reading without its word breaks. one[i] and two[i] are the groups that start at letter i. */
typedef struct unbroken {
    int len;
    int32_t background;
    int32_t one[MAX_LEN];
    int32_t two[MAX_LEN];
} unbroken;

typedef struct prepared {
    int word_count;
    unbroken whole;
    unbroken words[MAX_WORDS];
} prepared;

static void prepare(const uint8_t *letters, int len, const int16_t *background, unbroken *out) {
    out->len = 0;
    uint8_t kept[MAX_LEN];
    for (int i = 0; i < len && out->len < MAX_LEN; i++) {
        if (letters[i] < LETTERS) {
            kept[out->len++] = letters[i];
        }
    }
    int32_t best[MAX_LEN + 1] = {0};
    for (int i = 0; i < out->len; i++) {
        out->one[i] = 1 + kept[i];
        out->two[i] = i + 1 < out->len ? 1 + LETTERS + kept[i] * LETTERS + kept[i + 1] : 0;
    }
    if (background != NULL) {
        for (int i = 1; i <= out->len; i++) {
            best[i] = best[i - 1] + background[out->one[i - 1]];
            if (i > 1 && best[i - 2] + background[out->two[i - 2]] > best[i]) {
                best[i] = best[i - 2] + background[out->two[i - 2]];
            }
        }
    }
    out->background = best[out->len];
}

static void prepare_reading(const texts *t, int reading, const int16_t *background, prepared *out) {
    const uint8_t *letters = t->letters + t->reading_start[reading];
    int len = t->reading_start[reading + 1] - t->reading_start[reading];
    prepare(letters, len, background, &out->whole);
    out->word_count = 0;
    for (int i = 0; i < len;) {
        int end = i;
        while (end < len && letters[end] < LETTERS) {
            end++;
        }
        if (end > i) {
            if (out->word_count == MAX_WORDS) {
                out->word_count = MAX_WORDS + 1;
                break;
            }
            prepare(letters + i, end - i, background, &out->words[out->word_count++]);
        }
        i = end + 1;
    }
}

static inline int32_t larger(int32_t a, int32_t b) {
    return a > b ? a : b;
}

/* The best joint weight of two readings over every way to cut both into linked groups. */
static int32_t joint(const unbroken *a, const unbroken *b, const int16_t *weights) {
    int32_t rows[3][MAX_LEN + 1];
    for (int i = 0; i <= a->len; i++) {
        int32_t *row = rows[i % 3];
        const int32_t *up1 = i > 0 ? rows[(i + 2) % 3] : NULL;
        const int32_t *up2 = i > 1 ? rows[(i + 1) % 3] : NULL;
        const int16_t *none = weights;
        const int16_t *one = i > 0 ? weights + (size_t)a->one[i - 1] * GROUPS : NULL;
        const int16_t *two = i > 1 ? weights + (size_t)a->two[i - 2] * GROUPS : NULL;
        for (int j = 0; j <= b->len; j++) {
            int32_t best = i == 0 && j == 0 ? 0 : LOW;
            int32_t b1 = j > 0 ? b->one[j - 1] : 0;
            int32_t b2 = j > 1 ? b->two[j - 2] : 0;
            if (j > 0) {
                best = larger(best, row[j - 1] + none[b1]);
            }
            if (j > 1) {
                best = larger(best, row[j - 2] + none[b2]);
            }
            if (i > 0) {
                best = larger(best, up1[j] + one[0]);
                if (j > 0) {
                    best = larger(best, up1[j - 1] + one[b1]);
                }
                if (j > 1) {
                    best = larger(best, up1[j - 2] + one[b2]);
                }
            }
            if (i > 1) {
                best = larger(best, up2[j] + two[0]);
                if (j > 0) {
                    best = larger(best, up2[j - 1] + two[b1]);
                }
                if (j > 1) {
                    best = larger(best, up2[j - 2] + two[b2]);
                }
            }
            row[j] = best;
        }
    }
    return rows[a->len % 3][b->len];
}

/* Pair the words of a with those of b in any order. weakest receives the largest possible weight of the weakest pair
 * over complete pairings when the counts agree, and 0 otherwise. */
static int32_t pair_words(const prepared *a, const prepared *b, const int16_t *weights, int32_t *weakest) {
    int32_t scores[MAX_WORDS][MAX_WORDS];
    int32_t sum[1 << MAX_WORDS];
    int32_t least[1 << MAX_WORDS];
    int full = 1 << b->word_count;
    for (int i = 0; i < a->word_count; i++) {
        for (int j = 0; j < b->word_count; j++) {
            scores[i][j] = joint(&a->words[i], &b->words[j], weights) - a->words[i].background - b->words[j].background;
        }
    }
    for (int used = 0; used < full; used++) {
        sum[used] = used == 0 ? 0 : LOW;
        least[used] = used == 0 ? -LOW : LOW;
    }
    for (int i = 0; i < a->word_count; i++) {
        for (int used = full - 1; used >= 0; used--) {
            int32_t best = sum[used] - 4 * UNIT;
            int32_t best_least = LOW;
            for (int j = 0; j < b->word_count; j++) {
                if (used >> j & 1) {
                    int before = used & ~(1 << j);
                    best = larger(best, sum[before] + scores[i][j]);
                    int32_t low = least[before] < scores[i][j] ? least[before] : scores[i][j];
                    best_least = larger(best_least, low);
                }
            }
            sum[used] = best;
            least[used] = best_least;
        }
    }
    int32_t best = LOW;
    for (int used = 0; used < full; used++) {
        int unmatched = b->word_count - __builtin_popcount((unsigned)used);
        best = larger(best, sum[used] - 4 * UNIT * unmatched);
    }
    int shorter = a->word_count < b->word_count ? a->word_count : b->word_count;
    *weakest = a->word_count == b->word_count ? least[full - 1] : 0;
    return best - UNIT * shorter;
}

static void weigh(const float *log_prior, const float *a, const float *b, int16_t *weights) {
#pragma omp parallel for schedule(static)
    for (int g = 0; g < GROUPS; g++) {
        float best[GROUPS];
        for (int h = 0; h < GROUPS; h++) {
            best[h] = -1000.0f;
        }
        for (int c = 0; c < CLASSES; c++) {
            float left = log_prior[c] + a[c * GROUPS + g];
            const float *right = b + c * GROUPS;
            for (int h = 0; h < GROUPS; h++) {
                best[h] = best[h] > left + right[h] ? best[h] : left + right[h];
            }
        }
        for (int h = 0; h < GROUPS; h++) {
            weights[g * GROUPS + h] = (int16_t)lrintf(best[h] * UNIT);
        }
    }
    weights[0] = -16000;
}

static int limited(const texts *t, int text, int max_readings) {
    int count = t->text_start[text + 1] - t->text_start[text];
    return count > max_readings ? max_readings : count;
}

static int32_t best_background(const texts *t, const prepared *readings, int first, int count) {
    int32_t best = LOW;
    for (int i = first; i < first + count; i++) {
        best = larger(best, readings[i].whole.background - t->reading_cost[i]);
    }
    return best;
}

static int32_t compare(const texts *t, const prepared *readings, int a, int b, const int16_t *weights, const policy *p,
                       int *best_a, int *best_b) {
    int count_a = limited(t, a, p->max_readings);
    int count_b = limited(t, b, p->max_readings);
    int first_a = t->text_start[a];
    int first_b = t->text_start[b];
    if (count_a == 0 || count_b == 0) {
        return LOW;
    }
    int32_t top_a = best_background(t, readings, first_a, count_a);
    int32_t top_b = best_background(t, readings, first_b, count_b);
    int32_t best = LOW;
    for (int i = 0; i < count_a; i++) {
        for (int j = 0; j < count_b; j++) {
            const prepared *x = &readings[first_a + i];
            const prepared *y = &readings[first_b + j];
            int32_t own = x->whole.background + y->whole.background;
            int32_t base = p->shared_background ? top_a + top_b : own;
            int32_t score = joint(&x->whole, &y->whole, weights) - base;
            if (p->words && x->word_count > 1 && y->word_count > 1 && x->word_count <= MAX_WORDS &&
                y->word_count <= MAX_WORDS) {
                int32_t weakest;
                int32_t paired = pair_words(x, y, weights, &weakest) + own - base;
                score = larger(score, paired);
                if (weakest < 0) {
                    score += weakest / 2;
                }
            }
            score -= t->reading_cost[first_a + i] + t->reading_cost[first_b + j];
            if (score > best) {
                best = score;
                *best_a = i;
                *best_b = j;
            }
        }
    }
    return best - (int32_t)lrint(p->reading_cost * log2((double)count_a * count_b));
}

/* Score pairs that are sorted by language pair. links holds log2 probabilities by language, class and group. */
void score_pairs(const texts *t, int32_t text_count, int32_t pair_count, const int32_t *pairs, const float *log_prior,
                 const float *links, const int16_t *backgrounds, const policy *p, int32_t *scores, int32_t *chosen) {
    int16_t *weights = malloc(sizeof *weights * GROUPS * GROUPS);
    prepared *readings = malloc(sizeof *readings * (size_t)(t->text_start[text_count] + 1));
    if (weights == NULL || readings == NULL) {
        abort();
    }
#pragma omp parallel for schedule(static)
    for (int32_t text = 0; text < text_count; text++) {
        for (int i = t->text_start[text]; i < t->text_start[text + 1]; i++) {
            prepare_reading(t, i, backgrounds + (size_t)t->text_language[text] * GROUPS, &readings[i]);
        }
    }
    for (int32_t start = 0; start < pair_count;) {
        int la = t->text_language[pairs[2 * start]];
        int lb = t->text_language[pairs[2 * start + 1]];
        int32_t end = start;
        while (end < pair_count && t->text_language[pairs[2 * end]] == la &&
               t->text_language[pairs[2 * end + 1]] == lb) {
            end++;
        }
        weigh(log_prior, links + (size_t)la * CLASSES * GROUPS, links + (size_t)lb * CLASSES * GROUPS, weights);
#pragma omp parallel for schedule(dynamic, 64)
        for (int32_t k = start; k < end; k++) {
            int best_a = 0;
            int best_b = 0;
            scores[k] = compare(t, readings, pairs[2 * k], pairs[2 * k + 1], weights, p, &best_a, &best_b);
            if (chosen != NULL) {
                chosen[2 * k] = best_a;
                chosen[2 * k + 1] = best_b;
            }
        }
        start = end;
    }
    free(readings);
    free(weights);
}

typedef struct lattice {
    double step[MAX_LEN + 1][MAX_LEN + 1][3][3];
    double forward[MAX_LEN + 1][MAX_LEN + 1];
    double backward[MAX_LEN + 1][MAX_LEN + 1];
} lattice;

/* One pass over a true pair: add the expected uses of each class and group to counts. */
static double count_pair(lattice *l, const unbroken *a, const unbroken *b, const double *prior, const double *pa,
                         const double *pb, double *counts_a, double *counts_b, double *counts_prior) {
    double before[3][CLASSES];
    for (int i = 0; i <= a->len; i++) {
        for (int m = 0; m < 3 && m <= i; m++) {
            int g = m == 0 ? 0 : m == 1 ? a->one[i - 1] : a->two[i - 2];
            for (int c = 0; c < CLASSES; c++) {
                before[m][c] = prior[c] * pa[g * CLASSES + c];
            }
        }
        for (int j = 0; j <= b->len; j++) {
            double total = i == 0 && j == 0 ? 1.0 : 0.0;
            for (int m = 0; m < 3 && m <= i; m++) {
                for (int n = 0; n < 3 && n <= j; n++) {
                    if (m + n == 0) {
                        continue;
                    }
                    int h = n == 0 ? 0 : n == 1 ? b->one[j - 1] : b->two[j - 2];
                    const double *right = pb + h * CLASSES;
                    double sum = 0.0;
                    for (int c = 0; c < CLASSES; c++) {
                        sum += before[m][c] * right[c];
                    }
                    l->step[i][j][m][n] = sum;
                    total += sum * l->forward[i - m][j - n];
                }
            }
            l->forward[i][j] = total;
        }
    }
    double whole = l->forward[a->len][b->len];
    if (!(whole > 0.0)) {
        return 0.0;
    }
    for (int i = a->len; i >= 0; i--) {
        for (int j = b->len; j >= 0; j--) {
            double total = i == a->len && j == b->len ? 1.0 : 0.0;
            for (int m = 0; m < 3 && i + m <= a->len; m++) {
                for (int n = 0; n < 3 && j + n <= b->len; n++) {
                    if (m + n > 0) {
                        total += l->step[i + m][j + n][m][n] * l->backward[i + m][j + n];
                    }
                }
            }
            l->backward[i][j] = total;
        }
    }
    for (int i = 0; i <= a->len; i++) {
        for (int m = 0; m < 3 && m <= i; m++) {
            int g = m == 0 ? 0 : m == 1 ? a->one[i - 1] : a->two[i - 2];
            for (int j = 0; j <= b->len; j++) {
                for (int n = 0; n < 3 && n <= j; n++) {
                    double use = m + n == 0 ? 0.0 : l->forward[i - m][j - n] * l->backward[i][j] / whole;
                    if (use * l->step[i][j][m][n] < 1e-6) {
                        continue;
                    }
                    int h = n == 0 ? 0 : n == 1 ? b->one[j - 1] : b->two[j - 2];
                    for (int c = 0; c < CLASSES; c++) {
                        double share = use * prior[c] * pa[g * CLASSES + c] * pb[h * CLASSES + c];
                        counts_a[g * CLASSES + c] += share;
                        counts_b[h * CLASSES + c] += share;
                        counts_prior[c] += share;
                    }
                }
            }
        }
    }
    return log2(whole);
}

/* Expected counts over true pairs, in fixed chunks so that the sums never depend on the threads. chosen says which
 * readings to use. links holds probabilities by language, group and class. Returns the total log2 likelihood. */
double count_links(const texts *t, int32_t pair_count, const int32_t *pairs, const int32_t *chosen, int32_t languages,
                   const double *prior, const double *links, double *counts, double *counts_prior) {
    size_t table = (size_t)languages * GROUPS * CLASSES;
    double *parts = calloc(CHUNKS * (table + CLASSES + 1), sizeof *parts);
    if (parts == NULL) {
        abort();
    }
#pragma omp parallel for schedule(dynamic, 1)
    for (int chunk = 0; chunk < CHUNKS; chunk++) {
        double *mine = parts + (size_t)chunk * (table + CLASSES + 1);
        lattice *room = malloc(sizeof *room);
        if (room == NULL) {
            abort();
        }
        unbroken a;
        unbroken b;
        for (int32_t k = chunk; k < pair_count; k += CHUNKS) {
            int32_t ta = pairs[2 * k];
            int32_t tb = pairs[2 * k + 1];
            int32_t ra = t->text_start[ta] + chosen[2 * k];
            int32_t rb = t->text_start[tb] + chosen[2 * k + 1];
            size_t la = (size_t)t->text_language[ta] * GROUPS * CLASSES;
            size_t lb = (size_t)t->text_language[tb] * GROUPS * CLASSES;
            prepare(t->letters + t->reading_start[ra], t->reading_start[ra + 1] - t->reading_start[ra], NULL, &a);
            prepare(t->letters + t->reading_start[rb], t->reading_start[rb + 1] - t->reading_start[rb], NULL, &b);
            mine[table + CLASSES] +=
                count_pair(room, &a, &b, prior, links + la, links + lb, mine + la, mine + lb, mine + table);
        }
        free(room);
    }
    double total = 0.0;
    for (int chunk = 0; chunk < CHUNKS; chunk++) {
        const double *mine = parts + (size_t)chunk * (table + CLASSES + 1);
        for (size_t i = 0; i < table; i++) {
            counts[i] += mine[i];
        }
        for (int c = 0; c < CLASSES; c++) {
            counts_prior[c] += mine[table + (size_t)c];
        }
        total += mine[table + CLASSES];
    }
    free(parts);
    return total;
}

/* Expected uses of groups of 1 or 2 letters when each language is spelled on its own. Every reading of a text counts,
 * and together they weigh as much as a text with one. */
void count_background(const texts *t, int32_t text_count, const int32_t *chosen_texts, const double *probabilities,
                      double *counts) {
    for (int32_t k = 0; k < text_count; k++) {
        int text = chosen_texts[k];
        size_t base = (size_t)t->text_language[text] * GROUPS;
        const double *p = probabilities + base;
        int first = t->text_start[text];
        int last = t->text_start[text + 1];
        for (int reading = first; reading < last; reading++) {
            unbroken a;
            prepare(t->letters + t->reading_start[reading], t->reading_start[reading + 1] - t->reading_start[reading],
                    NULL, &a);
            double forward[MAX_LEN + 2] = {1.0};
            double backward[MAX_LEN + 3] = {0};
            for (int i = 1; i <= a.len; i++) {
                forward[i] = forward[i - 1] * p[a.one[i - 1]] + (i > 1 ? forward[i - 2] * p[a.two[i - 2]] : 0.0);
            }
            backward[a.len] = 1.0;
            for (int i = a.len - 1; i >= 0; i--) {
                backward[i] = p[a.one[i]] * backward[i + 1] + (i + 1 < a.len ? p[a.two[i]] * backward[i + 2] : 0.0);
            }
            if (!(forward[a.len] > 0.0)) {
                continue;
            }
            double weight = 1.0 / forward[a.len] / (last - first);
            for (int i = 0; i < a.len; i++) {
                counts[base + (size_t)a.one[i]] += weight * forward[i] * p[a.one[i]] * backward[i + 1];
                if (i + 1 < a.len) {
                    counts[base + (size_t)a.two[i]] += weight * forward[i] * p[a.two[i]] * backward[i + 2];
                }
            }
        }
    }
}

/* Plain comparison: the letters of the longer reading, less change_cost for each letter to change. */
void score_plain(const texts *t, int32_t pair_count, const int32_t *pairs, int32_t max_readings, int32_t change_cost,
                 int32_t *scores) {
#pragma omp parallel for schedule(dynamic, 256)
    for (int32_t k = 0; k < pair_count; k++) {
        int a = pairs[2 * k];
        int b = pairs[2 * k + 1];
        int32_t best = LOW;
        for (int i = 0; i < limited(t, a, max_readings); i++) {
            unbroken x;
            int ra = t->text_start[a] + i;
            prepare(t->letters + t->reading_start[ra], t->reading_start[ra + 1] - t->reading_start[ra], NULL, &x);
            for (int j = 0; j < limited(t, b, max_readings); j++) {
                unbroken y;
                int rb = t->text_start[b] + j;
                prepare(t->letters + t->reading_start[rb], t->reading_start[rb + 1] - t->reading_start[rb], NULL, &y);
                int row[MAX_LEN + 1];
                for (int n = 0; n <= y.len; n++) {
                    row[n] = n;
                }
                for (int m = 1; m <= x.len; m++) {
                    int diagonal = row[0];
                    row[0] = m;
                    for (int n = 1; n <= y.len; n++) {
                        int change = diagonal + (x.one[m - 1] != y.one[n - 1]);
                        diagonal = row[n];
                        int skip = (row[n] < row[n - 1] ? row[n] : row[n - 1]) + 1;
                        row[n] = change < skip ? change : skip;
                    }
                }
                int longest = x.len > y.len ? x.len : y.len;
                if (longest > 0) {
                    best = larger(best, longest - change_cost * row[y.len]);
                }
            }
        }
        scores[k] = best;
    }
}
