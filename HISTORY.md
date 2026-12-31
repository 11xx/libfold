# How libfold grew out of music search

## From slugs to names

The first folding rules made short identifiers from headings. Stripping
combining marks took care of accents. A lookup table handled Latin ligatures
and special letters, along with Greek and Cyrillic.

Searching a music library put those rules to a different use. The search
engine added Japanese kana and a small kanji dictionary. It also needed to
highlight matches in the original artist name. A single letter such as ß
can become `ss`, so the engine kept a map from each output character back
to its source.

A separate tool used the same rules to sort music into directories by
initial. A name had to file under the letter a listener would search for.

## Why readings stay separate

A listener might type either `toukyou` or `tokyo` for 東京. Choosing a single
romanization loses a match. Joining the spellings end to end invents others,
such as `outo` across the join in `toukyoutokyo`.

The search engine kept a primary fold for substring search and offered
alternate readings for indexing. Even within one language, the reading can
depend on where a word ends. In 音樂觀, grouping 樂 with the character on
its left gives `yinyueguan`. Grouping it with the one on its right gives
`yinleguan`. libfold keeps both.

The rules grew into [editable tables](docs/editing.md) and a shared set of
[examples](tests/fold_cases.tsv). Keeping the readings in plain text made
it possible to correct a name without changing the engine.

## One engine for native code and WebAssembly

The [binary table format](data/FORMAT.md) let native code and WebAssembly
read the same data directly from memory. Including Unicode normalization
in those tables kept it in step with the folding rules on each platform.

Fixes to Korean pronunciation and Chinese word boundaries still reached
some implementations and missed others. libfold brought the rules into a
freestanding C11 library so applications could share the code as well as
the tables.

Naming the spelling conventions let applications choose which readings to
offer and explain where a match came from. For 東京, `toukyou` follows the
Japanese keyboard convention and `tokyo` follows Hepburn without macrons.

## From lists to paths

A substring search can find `fei` inside `wangfei`, but a word index
containing only `wangfei` misses that query. Listing `wang`, `fei` and
`wangfei` for 王菲 made each searchable. The list lost their relationship.
It could make `wang wangfei` look like a phrase in the name.

The [token graph](docs/search.md) keeps the places before and after each
word. Taking `wang` then `fei` reaches the same place as taking `wangfei`
in one step. Both paths cover the same name.

## Knowing when a list was cut

Every ambiguous word multiplies the readings of a name. A text that says
台北 four times already has more of them than a list should hold. An index
built from a cut list misses the readings that were left out, and nothing
in the text itself shows that.

`fold_all`, `fold_segments` and `fold_tokens` each report whether their
list is complete. The count of readings can't tell, because each script
has limits of its own. An application can keep the few texts with a cut
list aside and search their originals as well.

## From spellings to evidence

Шостакович reads as `shostakovich` and ショスタコーヴィチ as
`shosutakovichi`. More spellings would not make the two meet, and a rule
loose enough to join them also joins strangers.

The [matcher](docs/matching.md) weighs evidence instead. It lines up two names
and asks of each piece how often the two languages write one sound that
way. The answer is a score and the parts behind it, so a person can see why
two names were put together.

A table for every two languages would grow with each language added. In a
[links file](data/LINKS.md) each language says only how it writes 30 shared
classes, and any two meet there. The files are learned from Wikidata, whose
labels anyone may use, so libfold can include them. They stay outside the
library, because a search box never needs them.
