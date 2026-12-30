# Matching names

Шостакович and ショスタコーヴィチ share no letter and, once folded, few
spellings. libfold can still tell that they are likely one name, which
parts belong together, and how strong the evidence is.

Matching needs a [links file](../data/LINKS.md), which libfold does not
include. The interface may change before 1.0.

## Compare two names

```c
#include <stdio.h>
#include <string.h>

#include <fold.h>

/* links comes from fold_links_from_memory. */
static int compare(const fold_links *links, const char *ru, const char *ja) {
    fold_match_name *a = NULL;
    fold_match_name *b = NULL;
    fold_match match;
    fold_match_cutoffs cutoffs;
    int same = -1;
    if (fold_match_prepare_text(links, NULL, NULL, "ru", 2, ru, strlen(ru), &a) == FOLD_OK &&
        fold_match_prepare_text(links, NULL, NULL, "ja", 2, ja, strlen(ja), &b) == FOLD_OK &&
        fold_match_compare(NULL, a, b, &match) == FOLD_OK &&
        fold_links_cutoffs(links, "people", 6, &cutoffs) == FOLD_OK) {
        same = (int)fold_match_decide(&match, &cutoffs, 0, 0).answer;
    }
    fold_match_free(NULL, a);
    fold_match_free(NULL, b);
    return same;
}
```

Prepare a name once and keep it. Comparing two prepared names takes a few
microseconds. Give the language each name is written in, since the same
letters stand for other sounds elsewhere. Prepare both names with the same links file,
or the comparison is refused.

## Read the answer

- **Match:** the score is above the cutoff for a match.
- **Review:** the score is above the cutoff for review only.
- **No match:** the score is above neither, or the numbers differ.

A score equal to a cutoff is not above it. When only one name has a
number, the answer is review at most.

`reasons` says which of these decided. A name that is too long, has a
letter the links don't know or can't be read at all goes to review, unless
the numbers differ. A word that finds no partner lowers the score and
nothing more, so Adam Smith and Smith Adam John can be a match.

Take ordinals out of a name before you prepare it and pass them to
`fold_match_decide`. Louis XIV and Louis XV are then never a match.

The cutoffs are strict about names that look alike, so many true pairs
land in review. Of the places that score above the lower cutoff, more than
half do. Other names can let more wrong pairs through than the names
behind the cutoffs did. Treat a match as a strong hint and don't promise a
rate of errors. libfold compares text. It doesn't know whether two records
mean the same person.

## Show why

`fold_match_explain` gives the same score with its parts. For Дмитрий
Шостакович and Shostakovich Dmitri, `words` pairs Дмитрий with Dmitri and
Шостакович with Shostakovich. `links` goes down to the letters, such as Ш
beside Sh. Each part has its place in both originals and its evidence,
which is negative where the parts speak against a match. The place of a
word takes in the letters that its reading leaves out. Inside a word that
libfold reads from a dictionary, the places of single letters are
estimates.

The links are learned from pairs of names and not reviewed by anyone.
Call what they show inferred.

## Limits

- 64 readings for each name and 40 letters for each reading.
- Words pair in any order only when both names have 2 to 6 of them. A name
  written without spaces, such as 坂本龍一, is compared in the order it is
  written. Ryuichi Sakamoto is not found that way.
- Only the languages of the links file. The two that
  `make match-reference` builds hold 26.
