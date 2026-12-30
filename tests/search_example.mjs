// Run examples/search/search.js on the records and queries that test_fold_search_example.py writes to standard input.
import {readFileSync} from "node:fs";
import {Fold, Index, USUAL, readRecords} from "../examples/search/search.js";

const {wasm, records, queries, removed, limit, failing, text = ""} = JSON.parse(readFileSync(0, "utf-8"));
const index = new Index(await Fold.load(new Uint8Array(readFileSync(wasm))));
for (const record of records) index.add(...record);
for (const id of removed) index.remove(id);
if (failing) {
    const spell = index.fold.spell;
    index.fold.spell = () => { throw new Error("out of memory"); };
    try {
        index.add(...failing);
    } catch {
        index.fold.spell = spell;
    }
}
const found = queries.map(query => index.search(query, limit)).map(
    ({hits, unchecked}) => [hits.map(({id, title, how}) => [id, title, how]), unchecked]);
process.stdout.write(JSON.stringify({usual: USUAL, found, read: readRecords(text),
                                      entries: index.words.entries.size + index.keys.entries.size}));
