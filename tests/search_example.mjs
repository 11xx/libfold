// Run examples/search/search.js on the records and queries that test_fold_search_example.py writes to standard input.
import {readFileSync} from "node:fs";
import {Fold, Index, USUAL} from "../examples/search/search.js";

const {wasm, records, queries, removed, limit} = JSON.parse(readFileSync(0, "utf-8"));
const index = new Index(await Fold.load(new Uint8Array(readFileSync(wasm))));
for (const record of records) index.add(...record);
for (const id of removed) index.remove(id);
const found = queries.map(query => index.search(query, limit)).map(
    ({hits, unchecked}) => [hits.map(({id, title, how}) => [id, title, how]), unchecked]);
process.stdout.write(JSON.stringify({usual: USUAL, found}));
