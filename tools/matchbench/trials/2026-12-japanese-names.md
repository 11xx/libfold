# Development trial: readings of Japanese names of people

Written before any changed reading was scored. This is a development run on names that may be looked at. It is not a blind
sample and decides no gate.

## What it asks

Sudachi's dictionary finds many more Japanese names of people than libfold does. How much of that comes from family and given names
that libfold does not list, and what does listing them cost?

## Where the misses come from

Before any change, on the 4,778 Japanese people in the five development folds of [the match test](../README.md), 52.8 percent have a
reading that equals what someone would type for the name, long vowels aside. A name has 3.5 readings on average. For the
4,529 names in kanji alone:

| Family name | Given name | Names | A right reading |
| --- | --- | ---: | ---: |
| Listed | Listed | 2,098 | 78 percent |
| Listed | Not listed | 1,078 | 42 percent |
| Not listed | Listed | 896 | 27 percent |
| Not listed | Not listed | 457 | 8 percent |

Listed means that some division of the name has that part in `ja/names.tsv`. The reader puts a name together from two listed parts, or
from one listed part and the usual sounds of each kanji in the other. With no listed part it reads the kanji as ordinary words.

## The source

Wikidata, public domain (CC0): people with a Japanese label in the property for a name in kana. Family and given names are counted over these
people, and only the counted parts go into the tables, never a person. These people take no part:

- everyone in the half of the items that `wikidata.py` keeps out of every draw, for a later sealed sample
- everyone in the sealed sample drawn from Wikidata
- everyone whose whole spelling is among the Japanese people of the archives, in any fold

So a name that is scored never taught the tables its own reading. It can share a family name or a given name with people who did.

## What gets tried

1. **Listed parts.** A part goes in when at least N people have it, with its commonest reading, and with its second one when at
   least a fifth of them have that. N is the largest of 2, 3, 5 and 10 whose share of right readings is within one point of
   N = 2. The new parts only count inside a whole name, so they are no words of their own in other text.
2. **は in a name.** After a listed family name, は at the start of a listed given name in kana is `ha`, not the particle `wa`.
3. **Two unlisted parts.** Usual sounds for both parts, only if at least 5 percent of the names still have no listed part after step 1.

## What gets measured

- the share of the 4,778 names with a right reading, and how many readings a name has
- the share found at 1 wrong in 10,000 by `run.py` with links learned anew, on Japanese people, and on people and places with a
  Japanese or a Chinese side
- the same for the 4,755 Japanese words and the 5,000 Chinese words in development, which are other text in the same letters
- the size of the default tables

The Japanese people of the sample from Wikidata serve as a second set once that sample is on `main`. They are scored after everything
else is settled.

## What each result will change

| Result | What follows |
| --- | --- |
| Step 1 adds fewer than 10 points of right readings | The lists stay out, and the page says so |
| A row of `tests/fold_cases.tsv` changes | The change is taken back unless the old row is wrong by a source that the commit names |
| Right readings of Japanese or Chinese words fall by more than 0.1 points | The step that does it is narrowed or taken back |
| Japanese people, or people or places with a Japanese or Chinese side, are found less often than before with the whole 95% range below zero | The same |
| The default tables grow by more than 10 percent | The next larger N is taken |
| The second set gains less than half of what development gains | The page says that the repair carries over badly, and no number from development is quoted alone |
| Any other result | Nothing. It is reported as it is |

## What it showed

Added after scoring. Everything above this heading is as it was committed before the first score.

Share of Japanese people with a right reading, and found at 1 wrong in 10,000 with links learned anew and the flat charge. The cutoffs come from
5 million random pairs, for each fold a million on development:

| | Right reading | Readings for a name | Found |
| --- | ---: | ---: | ---: |
| Development, before | 52.8 | 3.5 | 64.9 |
| Development, after | 71.6 | 4.0 | 80.5 |
| Wikidata, before | 61.2 | 3.4 | 70.0 |
| Wikidata, after | 75.4 | 3.9 | 84.4 |
| Wikidata, Sudachi | 61.4 | 1.0 | 83.5 |

The gain on Wikidata is 14.5 points (11.4 to 17.3), so the repair carries over. libfold is 0.9 points ahead of Sudachi there (-2.9 to
4.4), which can be chance. On development the gain is 15.6 points (14.4 to 16.8). The ranges set the cutoff again in each of 1,000 draws of whole people.

The rows for Wikidata are a check and no fresh test. The first score there was 82.7 with a million random pairs, against 69.7 before and 83.3 for
Sudachi, and 74.7 percent had a right reading. A review then found faults in the lists. They were corrected as
[described below](#readings-cut-from-longer-names) and scored again. With 5 million pairs the first lists find 83.7.

- **No right reading is lost** on any of the 4,778 names. The names still misread mostly have both parts listed with another
  sound, such as 学 as Gaku where the person is called Manabu.
- **Other languages** stay as they were: over all pairs of languages, people and places move by 0.05 points, and pairs with a Japanese or a
  Chinese side by less than half a point, all within chance.
- **Two unlisted parts** were not tried. After step 1 only 0.6 percent of the names have no listed part.
- **One row** of `tests/fold_cases.tsv` changes. 大家啓太郎 gains a reading and loses none.
- **The default tables** grow by 8.1 percent, 226 KB. Reading a Japanese name takes about 25 microseconds instead of 16, and other
  text as long as before.

### Names that share a part with the source

Of the 699 people from Wikidata, by the parts of their written name that also occur in the source, and by those that the new lists hold:

| Parts shared | With anyone in the source | Right, before and after | With the new lists | Right, before and after |
| --- | ---: | --- | ---: | --- |
| Family and given name | 540 | 378, 462 | 18 | 6, 16 |
| One of them | 146 | 47, 62 | 349 | 187, 266 |
| None | 13 | 3, 3 | 332 | 235, 245 |

The gain is on names whose parts other people share. With 13 names that share nothing, the sample can't show how a name with unseen parts fares.

The people of the sample are left out of the source by item and by whole spelling. 16 of them have a namesake there, another person whose
name is written the same, and the first score still counted those namesakes. That changed no row of its lists.

### Readings cut from longer names

The first lists gave some single kanji the reading of a longer name, such as `おばま` for 小 from 小浜. So 小太郎 read as `obamatarou`
and 清一郎 as `kiyomotoichirou`. Three causes:

- **Ties.** A name whose parts occur once scores the same wherever it is split, and the shortest family name won. A half whose sound can't be
  divided into known sounds of its kanji now counts a hundredth, and a tie goes to a family name of two kanji.
- **Halves with no shape of a name,** as in 一 and ノ瀬. Such a split is no longer counted.
- **Thin evidence.** Three people had to share the written part, but its reading could come from one of them. Now two people need to have
  it, and three when the kanji do not explain it.

Holders of titles take no part: 初代 at the start of the name, 代目 anywhere, or 天皇, 親王, 女王 or 太夫 at its end. A given name that begins
with 郎 is left out too, because it is the rest of a longer one such as 八郎右衛門. No name of either sample reads differently for these two rules.

| Readings of a single kanji that no other table lists for it | First lists | Now |
| --- | ---: | ---: |
| Family names | 45 | 8 |
| Given names | 391 | 182 |

The family names are 坂 `ばん`, 新 `あたらし`, 朴 `ぱく`, 趙 `ちょう` and `ちょ`, 鄭 `ちょん`, 金 `きむ` and 黄 `こう`. The given ones that are left are
readings such as 信 `まこと`, 毅 `たけし` and 望 `のぞむ`.

One rule of the reader changed too. A name known by one part gives way to a listed word that goes on beyond its family name. Without that,
宇多田光 would read as `udatamitsu`, from the family name 宇多.

### What other text gains

A stretch of kanji that is no name can still look like one. These get a reading that they did not have:

| Development text | Items | Gain a reading as a name | Readings for an item, before and after |
| --- | ---: | ---: | --- |
| Japanese words | 4,797 | 0 | 2.649, 2.649 |
| Chinese words | 6,345 | 4 | 1.852, 1.854 |
| Chinese titles | 537 | 4 | 1.676, 1.685 |
| Places in Japanese | 2,241 | 0 | 1.725, 1.725 |
| Places in Chinese | 3,529 | 2 | 1.823, 1.824 |
| People in Chinese | 1,565 | 3 | 1.737, 1.739 |

Right readings of Japanese words stay at 91.5 percent and of Chinese words at 99.1.

### Where it went another way than planned

The rule for N led to a table that is too large, and to N = 5 with 64.4 percent. These numbers are from the first lists:

| N | Right readings with lists alone | Growth of the tables |
| --- | ---: | ---: |
| 2 | 68.9 | 18.1 percent |
| 3 | 67.1 | 10.9 percent |
| 5 | 64.4 | 5.7 percent |

Three changes, all chosen on the same development names, do better:

- N is 3, and a given name that the reader already gets right from the usual sounds of its kanji takes no row.
- A family name of one kanji needs 20 people. Almost any kanji is somebody's family name, and rare ones gave Chinese names of
  three kanji a Japanese reading.
- The usual sounds of 1,929 more kanji at a place in a name are learned from the same people, where at least half agree. They serve only names of
  four kanji or more in which one part is known. This was not in the plan and added about 4 points to the first lists.

### The names that led here

| Name | Reading now |
| --- | --- |
| 梶芽衣子 | `kajimeiko` |
| 志方あきこ | `shikataakiko` |
| 稲垣貴繁 | `inagakitakashige` |
| 柳川和樹 | `yanagawakazuki`, after `yanagigawakazuki` |
| 霜月はるか | `shimotsukiharuka`, and no more `shimotsukiwaruka` |
| 片霧烈火, 春奈るな, 藍井エイル | Still wrong. Their family names belong to fewer than three people of the source, and none gets a row of its own |
