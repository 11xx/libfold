# Matching names

Шостакович and ショスタコーヴィチ share no letter and, once folded, few
spellings. libfold can still tell that they are likely one name, which
parts belong together, and how strong the evidence is.

```sh
build/fold-cli --match people ru Шостакович ja ショスタコーヴィチ
```

```text
match: score 783, review above 240, match above 692
  Шостакович = ショスタコーヴィチ  +840  Шо>ショ с>ス та>タ ко>コー ви>ヴィ ч>チ
```

What each language does with a sound is in a [links file](../data/LINKS.md).
libfold comes with two, `links.full` and `links.small`. The second takes a
sixth of the space and keeps less of what sets a language apart. Start with
`links.full`. The interface may change before 1.0.

## Compare two names

```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fold.h>

static fold_match_name *prepare(const fold_links *links, const char *language, const char *text) {
    fold_match_name *name = NULL;
    fold_match_prepare_text(links, NULL, NULL, language, strlen(language), text, strlen(text), &name);
    return name; /* NULL when it failed. */
}

int main(int argc, char **argv) {
    static const char *const answers[] = {"no match", "review", "match"};
    static unsigned char data[1 << 20]; /* Has to stay as long as the links are in use. */
    size_t size = 0;
    FILE *file = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (file != NULL) {
        size = fread(data, 1, sizeof data, file);
        fclose(file);
    }

    const fold_links *links = NULL;
    void *storage = malloc(fold_links_storage_size());
    if (fold_links_from_memory(data, size, storage, fold_links_storage_size(), &links) != FOLD_OK) {
        fputs("not a links file\n", stderr);
        return 1;
    }

    fold_match_name *ru = prepare(links, "ru", "Дмитрий Шостакович");
    fold_match_name *en = prepare(links, "en", "Shostakovich Dmitri");
    fold_match match;
    fold_match_cutoffs cutoffs;
    if (fold_match_compare(NULL, ru, en, &match) != FOLD_OK ||
        fold_links_cutoffs(links, "people", 6, &cutoffs) != FOLD_OK) {
        return 1;
    }
    fold_match_answer answer = fold_match_decide(&match, &cutoffs, 0, 0);
    printf("%s, score %d\n", answers[answer.answer], (int)answer.score);

    fold_match_free(NULL, ru);
    fold_match_free(NULL, en);
    free(storage);
    return 0;
}
```

Save it as `compare.c`.

```sh
cc -std=c11 -Iinclude compare.c build/libfold.a -o compare
./compare data/links/links.full
```

```text
match, score 1426
```

Prepare a name once and keep it. Comparing two prepared names takes a few
microseconds. Give the language each name is written in, since the same
letters stand for other sounds elsewhere. Prepare both names with the same links file,
or the comparison is refused.

## Find the links file

`make install` puts both files in `share/libfold`. The folder is a variable
of the pkg-config package:

```sh
pkg-config --variable=linksdir fold
```

A program without a file system can carry the file itself. `make links`
turns each file into an object, `build/links.full.o` and
`build/links.small.o`. `make wasm-links` puts the same two for WebAssembly in
`build/wasm32`. Link one of them beside the library and take the bytes from
`fold_links_data`:

```c
#include <fold.h>

/* storage has fold_links_storage_size() bytes. */
const fold_links *open_links(void *storage) {
    size_t size;
    const unsigned char *data = fold_links_data(&size);
    const fold_links *links = NULL;
    fold_links_from_memory(data, size, storage, fold_links_storage_size(), &links);
    return links; /* NULL when it failed. */
}
```

The library itself has no links, so a program that never compares names
doesn't grow.

## A language that the links don't know

Pass its code all the same, such as `sv` for Swedish. The name is read by the
conventions of its language and compared through `und`, a general row that
stands for no language in particular. Both links files have it. A file without
it refuses the name. `fold_links_language` says whether the links know a language.

- **It finds less.** For Swedish and 12 other languages in Latin or Cyrillic letters it loses 0 to 3
  points on average when the other name is in a language the links know, and 2 to 6 when neither is. For Japanese, Korean and
  Chinese, had the links not learned them, it would lose 16 to 32. [The trial](../tools/matchbench/trials/2026-12-new-languages.md)
  used names from Wikidata only, and single languages lose more than the average.
- **It needs readings.** Where libfold leaves a script unread, there is nothing to compare and the answer is review.
- **Use the codes of the links.** `jpn` is not `ja`. It gets the general row and finds less. Only `fold-cli` says so.
  A tag such as `zh-Hant` is refused.

The links can learn a new language from names that are spelled in it and in others. How many it takes depends on the
language. In the trial 64 names were shown to come within 5 points of thousands for Greek, Thai, Ukrainian and Vietnamese. For
East Asia, India and the 13 languages above that was not shown. [The links file](../data/LINKS.md#languages-that-a-file-lacks) has the
result for each group.

## Read the answer

- **Match:** the score is above the cutoff for a match.
- **Review:** the score is above the cutoff for review only.
- **No match:** the score is above neither, or the numbers differ.

A score equal to a cutoff is not above it. When only one name has a
number, the answer is review at most.

`reasons` says which of these decided. A name that is too long, has a
letter the links don't know or can't be read at all goes to review, unless
the numbers differ. A word that finds no partner lowers the score and
nothing more, so Adam Smith and Smith Adam John go to review.

Take ordinals out of a name before you prepare it and pass them to
`fold_match_decide`. Louis XIV and Louis XV are then never a match.
`fold-cli --match` doesn't do this and reads XIV as letters.

The cutoffs are strict about names that look alike, so many true pairs
land in review. Of the true pairs in [the test](#how-well-it-works) that score above the
lower cutoff, 4 in 10 people and half of the places do. Other names can let more wrong pairs through than the names
behind the cutoffs did. Treat a match as a strong hint and don't promise a
rate of errors. libfold compares text. It doesn't know whether two records
mean the same person.

## How well it works

[A test on fresh names](../tools/matchbench/blind/2026-12-links-gate.md) decided whether
libfold includes the files: 8,194 people and 3,200 places from Wikidata in the 23
languages, scored once under rules written before. It counts how many true pairs score
higher than all but 1 in 10,000 random pairs, in percent:

| | People | Places |
| --- | ---: | ---: |
| `links.full` | 91.8 | 86.2 |
| `links.small` | 91.3 | 84.8 |
| [AnyAscii](https://github.com/anyascii/anyascii)'s spellings with links of their own | 91.1 | 82.9 |
| A ten-line rule for similar letters | 56.3 | 32.9 |

Most of the gain over simple rules comes from the learned links, which work with other
spellings too. `links.full` is ahead of AnyAscii with links of its own by 0.6 points on people (0.3 to 1.0) and
3.3 on places (2.0 to 4.2). Each of the two was learned with the settings that suit it. With the same settings for both, in
the size of `links.small`, libfold's readings give 1.1 points more on people (0.7 to 1.5) and 3.6 on places (2.3 to 4.9).
They help most in Thai, Tamil, Telugu, Arabic and Persian.

- **No language is weak as a whole** beside AnyAscii. In 12 of the 23 the two tie on people.
- **People between Chinese and Japanese** are 3.9 points behind AnyAscii. The two languages often write
  a name with the same characters. libfold reads each in its own language, so that likeness is lost.
  [Compare the characters first](#limits).
- **Chinese with Thai** is the lowest of the reported pairs of scripts, with 70 percent of people and 51 percent of
  places. Latin letters count as one script there, so a single pair of languages can be lower.
- **Other names will differ.** Those of the test are names that Wikidata has in many languages.

## Show why

`fold_match_explain` gives the same score with its parts. `fold-cli --match`
prints them, with letters that share a character put together:

```sh
build/fold-cli --match people ru 'Дмитрий Шостакович' en 'Shostakovich Dmitri'
```

```text
match: score 1426, review above 240, match above 692
  Дмитрий = Dmitri  +548  Д>D м>m и>i т>t р>r ий>i
  Шостакович = Shostakovich  +986  Ш>Sh о>o с>s т>t а>a к>k о>o в>v и>i ч>ch
```

`words` has the pairs of words and `links` goes down to the letters. Each
part has its place in both originals and its evidence, which is negative
where the parts speak against a match. The place of a word takes in the
letters that its reading leaves out. Inside a word that libfold reads from a
dictionary, the places of single letters are estimates.

The links are learned from pairs of names and not reviewed by anyone.
Call what they show inferred.

## Limits

- **The same characters in two languages are no match by themselves.** 黒澤明 in Japanese and 黑澤明 in Chinese are
  read `kurosawaakira` and `heizeming`, and the answer is no match. Fold both with `fold_primary` first: it gives 黑泽明 for each,
  and equal folds are the same spelling.
- 64 readings for each name and 40 letters for each reading.
- Words pair in any order only when both names have 2 to 6 of them, and the answer doesn't say when one has more. A name
  written without spaces, such as 坂本龍一, is compared in the order it is
  written. Ryuichi Sakamoto is not found that way.
- Both links files know 23 languages: ar bn de el en fa fr he hi hy ja ka ko lt
  pl ru ta te th tr uk vi zh. [Any other](#a-language-that-the-links-dont-know) is
  compared less well.
- A name with a rare Han character can have no reading in a build with
  `FOLD_DATA_PROFILE=unlicense-core`. It goes to review.
