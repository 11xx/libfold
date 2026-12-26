# Indexing text

Keep the original text for display and for rebuilding the index. Different
names can share a search spelling, so a fold cannot identify a record.

## Substring search

Index the readings from `fold_all` separately. Fold the query with `fold_text`
and look for it inside each reading. For example, `sakamoto` matches the
first part of `sakamotoryuichi`. For long, ambiguous text, `fold_all` may
return a selection of the possible readings.

To highlight 坂本 in 坂本龍一, use the matching reading's `src_index`.
It maps output positions to input positions, both in Unicode scalars.
Convert UTF-8 byte offsets to scalar positions before looking them up.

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
A join can also skip an apostrophe, as in `oconnor` for O'Connor.

A token with `FOLD_TOKEN_BREAK` follows a written space or punctuation mark.
Without it, the words touch in the original, as 王 and 菲 do. Scripts marked
`FOLD_TOKEN_UNSPACED` can leave out breaks, so don't require one there.
The list's `ends_in_break` tells you whether the last word of a query is
finished or may be the start of a longer one.

Places tell you what can come next. Source ranges tell you what to highlight.
For `fei`, the range is [1, 2) in Unicode scalars (`begin`, `end`) and
[3, 6) in UTF-8 bytes (`byte_begin`, `byte_end`). Both exclude the end.

## Coherent and mixed spellings

For Müller Müller, both `mueller mueller` and `mueller muller` follow a path.
The first uses one spelling rule throughout. The second mixes the German
spelling with the primary fold. Allow mixed paths if that's how people type.

To require a **coherent** path, keep the styles that its tokens have in
common. Start with the first token's two `styles` values. For each next
token, bitwise AND each value with its counterpart. Reject the path when
`fold_styles_agree` returns false on the pair. This tests whether a common
style remains for each script. For a path through the whole text, include
`FOLD_TOKEN_SILENT` so you can cross text that contributes no letters.

## SQLite FTS5

`build/fold-cli --tokens` prints distinct index spellings separated by spaces
for the FTS5 `ascii` tokenizer. See the [SQLite tests](../tests/test_fold_fts5_sqlite.py).
Use this list to find candidates. Check phrases and count occurrences in the
original text's graph. Inspect it with `build/fold-cli --graph`.

For accent-sensitive search, request `FOLD_TOKEN_SURFACE` on both sides.
It keeps the written form in Unicode NFC. Check the token list's `complete`
flag before saving an index entry. A word or join with too many combinations
can leave the list incomplete.

## Saved indexes

Use the same conventions for indexing and querying. Selecting more conventions
can combine spelling rules and change a token. Store `fold_cache_signature(tables, options)`
and the requested token kinds. Rebuild from the originals when either changes.
The signature covers the engine, compiled tables and convention choice.
