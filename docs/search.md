# Indexing text

Keep the original text for display and for rebuilding the index. Different
names can share a search spelling, so a fold cannot identify a record.

`fold_status` is a `uint32_t`. Only `FOLD_OK` means success. Treat unknown
values as failures. On success, check the result's `complete` flag before
saving readings from `fold_all` or tokens from `fold_tokens`. If it's false,
a search of the index alone can miss a match. Keep those records available
for a fallback search.

## Substring search

Index the readings from `fold_all` separately. Fold the query with `fold_text`
and look for it inside each reading. For example, `sakamoto` matches the
first part of `sakamotoryuichi`. Check for an empty folded query first.
The letter ʔ folds to an empty string, which matches every string in
many substring searches.

`fold_all` returns at most 128 readings, primary first. It can leave out
readings even below that count. In that case `fold_all_result.complete`
is false. The `capped` flag from `fold_census` describes only the choice
of Chinese readings.

To highlight 坂本 in 坂本龍一, use the matching reading's `src_index`.
Convert UTF-8 byte offsets in the reading to Unicode scalar positions
before looking them up. Each entry points to a scalar in the original.
Several output letters can point to the same position. For example, both
letters of `ef` in `efchi` point to ε in ευχή, though they stand for ευ.
A combining mark may have no entry of its own. Extend display highlights
to whole character clusters. For a whole word, use the token's byte range.

## Words and their places

Call `fold_tokens` with `FOLD_TOKENS_INDEX` for word search. A token is one
spelling of a word or group of words. Each token connects two places in a
graph. Here are the choices for 王菲, a name written without a space.

| From | To | Spelling | Original text |
| --- | --- | --- | --- |
| 0 | 1 | 王 or `wang` | 王 |
| 1 | 2 | 菲 or `fei` | 菲 |
| 0 | 2 | `wangfei` | 王菲 |

A phrase follows a path. The next token's `from` must equal the previous
token's `to`. You can take `wang` then `fei`, or take the **joined** token
`wangfei` in one step. You can't take `wang` then `wangfei`. Both start at 0.
A join can also skip an apostrophe, as in `oconnor` for O'Connor. For a
long name, follow the individual words even if there is no join across
the whole name.

`FOLD_TOKEN_BREAK` marks a written separator before a token. An apostrophe
alone leaves the flag clear, as for `connor` in O'Connor. `FOLD_TOKEN_UNSPACED`
marks writing where a word boundary can occur without a space. The list's
`ends_in_break` reports a trailing separator. Your search decides whether
to allow a prefix match on the last word.

Read `token.text_len` bytes at `list.text + token.text`. The spellings
share a buffer, so don't rely on a NUL after each one. Use `from` and
`to` only within one graph. Source ranges tell you what to highlight.
For `fei`, the range is [1, 2) in Unicode scalars (`begin`, `end`) and
[3, 6) in UTF-8 bytes (`byte_begin`, `byte_end`). Both exclude the end.

For a path through the whole text, request
`FOLD_TOKENS_INDEX | FOLD_TOKEN_SILENT`. Follow silent tokens like any
other token, but skip their empty spellings when indexing.

## Coherent and mixed spellings

For Müller Müller, both `mueller mueller` and `mueller muller` follow a path.
The first uses one spelling rule throughout. The second mixes the German
spelling with the primary fold. Allow mixed paths if that's how people type.

To require one style per script throughout a path, start with
`fold_token_styles(&list, first)`. For each next token, update the
running set with `fold_styles_intersect(set, fold_token_styles(&list, next))`.
Reject the path if `fold_styles_agree(set)` returns false. Consecutive
tokens with the same `styles` index need no further intersection.

A style index belongs to one list. The last column of `fold-cli --graph`
shows this index. Zero permits every style. Treat the sets as opaque
and never persist their bits, which can change between releases.

## SQLite FTS5

`build/fold-cli --tokens` prints distinct index spellings separated by spaces
for the FTS5 `ascii` tokenizer. See the [SQLite tests](../tests/test_fold_fts5_sqlite.py).
Use this list to find candidates. The flat list omits the completeness
flag. If a word or join reaches a spelling limit, `fold_tokens` sets
`fold_token_list.complete` to false. Check phrases and count occurrences
in the original text's graph. Inspect it with `build/fold-cli --graph`.

For accent-sensitive search, request `FOLD_TOKEN_SURFACE` on both sides.
It keeps case and accents in Unicode NFC. To include joins as
`build/fold-cli --tokens-surface` does, request
`FOLD_TOKEN_SURFACE | FOLD_TOKEN_JOINED`.

## Choosing conventions

Passing NULL for the options or the convention set uses the table defaults.
An explicit empty set requests the primary fold alone. To extend or restrict
the defaults, copy them with `fold_conventions_default(tables)`, then use
`fold_conventions_find` to add a name or language or `fold_conventions_remove`
to drop an ID. Pass the set in `fold_options.conventions`. Each
`fold_convention` reports its membership in the defaults through `is_default`.

Conventions added after 1.0 stay off by default throughout 1.x.
`fold_conventions_all()` includes those too. In the CLI, compare
`--conventions default,NAME`, `--conventions all` and `--conventions NAME`.
The last form uses only the named selection. An explicit copy of the
defaults produces the same cache signature as NULL.

## Saved indexes

Copy the spellings and ranges you need before calling `fold_all_free`
or `fold_tokens_free`. Each list owns its items and their storage. Use
the same allocator that produced the list.

Use the same conventions for indexing and querying. Selecting more conventions
can combine spelling rules and change a token. Store `fold_cache_signature(tables, options)`
and the requested token kinds. Rebuild from the originals when either changes.
The signature covers the engine, compiled tables and convention choice.
