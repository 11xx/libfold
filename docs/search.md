# Indexing text

Keep the original text for display and for rebuilding the index. Different
names can share a search spelling, so a fold cannot identify a record.

## Substring search

Index each reading separately. Fold the query with `fold_text` and look for
it inside each reading. For example, `sakamoto` matches `sakamotoryuichi`.
For long, ambiguous text, libfold may return a selection of the possible
readings.

If you highlight matches, use the source map for the reading that matched.
Its positions count Unicode scalars. Convert byte offsets from a UTF-8
substring search to scalar positions before looking them up.

## Words and their places

`fold_tokens` gives the words of a text in every spelling. Each token has its
letters, the part of the text it was read from, and two numbers, `from` and
`to`, for the places before and after it. For 王菲:

| from | to | kinds | letters |
|---|---|---|---|
| 0 | 1 | character, fold, reading | 王 |
| 0 | 1 | reading | wang |
| 0 | 2 | reading, joined | wangfei |
| 1 | 2 | character, fold, reading | 菲 |
| 1 | 2 | reading | fei |

One token can come after another only when its `from` is the other's `to`.
Tokens that no reading has side by side never line up: 一宿将 gives `yi su`
and `qiang`, but no way from one to the other.

A way through the text can still mix conventions. It is one coherent reading
when the bitwise AND of its tokens' `styles` passes `fold_styles_agree`.

Every alternate appears however long the text is. `complete` is false when a
single word has more than 256 spellings, which takes a word that mixes several
scripts.

`fold-cli --graph` prints the tokens of a line.

## SQLite FTS5

Index `FOLD_TOKENS_INDEX`, and look for words with the same kinds.
`fold-cli --tokens` prints each of them once, with spaces between them, for the
FTS5 `ascii` tokenizer. The [SQLite tests](../tests/test_fold_fts5_sqlite.py)
show how. Such an index says which texts have a word. Check phrases and count
occurrences with the tokens of the original.

A joined token is a stretch that someone may type as one word: a Chinese word,
up to four Han characters, a Japanese, Thai, Lao or Tibetan run of up to 64
characters, or a Latin word with an apostrophe.

For accent-sensitive search, use `FOLD_TOKEN_SURFACE` on both sides. It keeps
the text as written.

## Saved indexes

Store `fold_cache_signature(tables, options)` alongside folded text and tokens.
Rebuild them from the originals when the signature changes. It combines the
engine version, a digest of the compiled data and the chosen conventions. `fold_version()` alone
cannot detect a table or profile change.

Choose the same conventions when you index and when you search. An index made
with every convention can lack a token that a narrower choice looks for.

Record the token options separately. Changing how you index text can require
a rebuild even with the same engine and tables.
