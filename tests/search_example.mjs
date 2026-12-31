// Run examples/search/search.js on the records and queries that test_fold_search_example.py writes to standard input.
import {readFileSync} from "node:fs";
import {ALIKE, Fold, Index, Links, SPOKEN, USUAL, readRecords} from "../examples/search/search.js";

const {wasm, records, queries, removed, limit, failing, links, review, text = ""} =
    JSON.parse(readFileSync(0, "utf-8"));
const fold = await Fold.load(new Uint8Array(readFileSync(wasm)));
const index = new Index(fold, links && new Links(fold, new Uint8Array(readFileSync(links))));
if (links) {
    let refused = false;
    try {
        new Links(fold, new Uint8Array(readFileSync(links)));
    } catch {
        refused = true;
    }
    if (!refused) throw new Error("a Fold took a second links file");
}
if (review !== undefined) index.links.review = review;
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
    ({hits, unchecked}) => [hits.map(({id, title, how, score = null}) => [id, title, how, score]), unchecked]);
process.stdout.write(JSON.stringify({usual: USUAL, spoken: SPOKEN, alike: ALIKE, found, read: readRecords(text),
                                      entries: index.words.entries.size + index.keys.entries.size + index.parts.size +
                                               [...index.sounds.values()].reduce((sum, held) => sum + held.size, 0)}));
