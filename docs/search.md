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

## SQLite FTS5

`fold_fts_tokens` produces space-separated tokens. For 王菲 the default
output is `王 菲 wang fei wangfei`. The [SQLite tests](../tests/test_fold_fts5_sqlite.py)
show how to index the result with the FTS5 `ascii` tokenizer.

The default output keeps each token once. Use the original text to check
phrases or count occurrences. A default index also accepts folded-only
queries. Either query mode can skip alternate readings.

For accent-sensitive search, use `FOLD_FTS_SURFACE_ONLY` on both sides.
It preserves diacritics and repeated tokens.

## Saved indexes

Store `fold_cache_signature(tables, options)` alongside folded text and tokens.
Rebuild them from the originals when the signature changes. It combines the
engine version, a digest of the compiled data and the chosen conventions. `fold_version()` alone
cannot detect a table or profile change.

Choose the same conventions when you index and when you search. An index made
with every convention can lack a token that a narrower choice looks for.

Record the token options separately. Changing how you index text can require
a rebuild even with the same engine and tables.
