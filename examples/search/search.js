// Search names and titles across writing systems in a page, with libfold and no other library.
//
// The same recipe as search.py, held in memory, and the same results in the same order. Copy Fold, Links
// and Index into your own page. Build fold_search.wasm with: make search-example. With a links file it also finds names
// that sound alike.

// One usual keyboard spelling for each language. The index holds every default reading, so this short list only decides
// how typed text in another script is spelled, and which spellings name a whole title.
export const USUAL = `latin-german latin-nordic latin-hungarian latin-serbo-croatian greek-customary cyrillic-common
cyrillic-russian cyrillic-ukrainian cyrillic-belarusian cyrillic-bulgarian cyrillic-macedonian cyrillic-serbian
cyrillic-kazakh cyrillic-uzbek cyrillic-tajik cyrillic-mongolian armenian-eastern armenian-western hebrew-common
arabic-common syriac-letters thaana-short indic-common thai-common lao-names tibetan-spoken japanese-hepburn
chinese-pinyin korean-names`.split(/\s+/);

// The languages whose sounds are tried for a text. The first line with one of its letters decides, and any other text
// is taken for English.
export const SPOKEN = [["\u3041-\u30ff", "ja"], ["\u3400-\u9fff", "zh ja"], ["\uac00-\ud7a3", "ko"],
                       ["\u0e01-\u0e5b", "th"], ["\u0900-\u097f", "hi"], ["\u0980-\u09ff", "bn"],
                       ["\u0b80-\u0bff", "ta"], ["\u0c00-\u0c7f", "te"], ["\u0590-\u05ff", "he"],
                       ["\u0600-\u06ff", "ar fa"], ["\u0370-\u03ff", "el"], ["\u0400-\u052f", "ru"],
                       ["\u0530-\u058f", "hy"], ["\u10a0-\u10ff", "ka"]];
const LETTERS = SPOKEN.map(([letters, found]) => [new RegExp(`[${letters}]`), found.split(" ")]);
// Consonants that languages often swap in a name. The other letters are left out.
export const ALIKE = ["pbfvw", "td", "kgq", "szjcx", "m", "n", "lr"];
const KINDS = new Map(ALIKE.flatMap(group => [...group].map(letter => [letter, group[0]])));
const NEAREST = 1000; // Names to compare for one search, those with the most consonants in common.
const FITS = 1000; // The cutoff for review suits a list of this many names. Each doubling adds DOUBLING to it.
const DOUBLING = 32;

const FOLD = 1 << 2, READING = 1 << 3, CHARACTER = 1 << 1, JOINED = 1 << 4, SILENT = 1 << 5, BREAK = 1 << 7;
const INDEX_KINDS = CHARACTER | FOLD | READING | JOINED;

// Levels of a whole title, best first. The first compares titles as written, and the others compare spellings without spaces.
const WRITTEN = 0, PRIMARY = 1, SPELLED = 2, SUPPLIED = 3;

// The fields of a record where a word was found.
const TITLE = 1, READINGS = 2, JOINS = 4, OTHERS = 8;

export class Fold {
    static async load(source) {
        const bytes = source instanceof Uint8Array ? source : await (await fetch(source)).arrayBuffer();
        return new Fold((await WebAssembly.instantiate(bytes)).instance.exports);
    }

    constructor(wasm) {
        this.wasm = wasm;
        this.usual = USUAL.map(name => {
            const at = wasm.search_convention(this.write(name));
            if (at === 0) throw new Error(`libfold has no convention called ${name}`);
            return this.bits(at);
        });
    }

    write(text) {
        const bytes = new TextEncoder().encode(text);
        const at = this.wasm.search_input(bytes.length);
        if (at === 0) throw new Error("the text is too long");
        new Uint8Array(this.wasm.memory.buffer).set(bytes, at);
        return bytes.length;
    }

    bits(at) {
        const parts = new BigUint64Array(this.wasm.memory.buffer.slice(at, at + 32));
        return parts.reduceRight((all, part) => (all << 64n) | part, 0n);
    }

    // The words of a text for the index, the spellings of the whole text in one word, and its paths: the text word by
    // word in the primary fold, then in one usual spelling for each language.
    spell(text) {
        const at = this.wasm.search_tokens(this.write(text), INDEX_KINDS | SILENT);
        if (at === 0) throw new Error("fold_tokens failed");
        const memory = this.wasm.memory.buffer;
        // fold_token_list and fold_token of fold.h, where a pointer and a size_t have four bytes.
        const list = new Uint32Array(memory, at, 13);
        const [letters, , , items, count, , conventions, conventionCount] = list;
        const last = list[12];
        const complete = new Uint8Array(memory)[at + 52] !== 0;
        const sets = [0n];
        for (let i = 0; i < conventionCount; i++) sets.push(this.bits(conventions + 32 * i));
        const decoder = new TextDecoder();
        const tokens = [], whole = [], starting = new Map();
        for (let i = 0; i < count; i++) {
            const [start, length, , , , , from, to, kind, set] = new Uint32Array(memory, items + 44 * i, 11);
            const word = clean(decoder.decode(new Uint8Array(memory, letters + start, length)));
            if (word) {
                tokens.push([word, (kind & (FOLD | JOINED)) === FOLD]);
                if (from === 0 && to === last && kind & (FOLD | READING)) whole.push(word);
            }
            if (!(kind & JOINED)) {
                if (!starting.has(from)) starting.set(from, []);
                starting.get(from).push({to, kind, used: sets[set], word});
            }
        }
        const paths = new Map();
        for (const usual of [0n, ...this.usual]) {
            if (usual === 0n || sets.some(used => used & usual)) {
                const path = walk(starting, last, usual);
                const same = JSON.stringify(path);
                if (path.length > 0 && !paths.has(same)) paths.set(same, path);
            }
        }
        return {tokens, whole, paths: [...paths.values()], complete};
    }
}

// How alike two names sound, from the bytes of a links file. A Fold holds one of them, so another file needs its own Fold.
export class Links {
    constructor(fold, bytes) {
        if (fold.links) throw new Error("this Fold has a links file already");
        this.wasm = fold.wasm;
        const input = this.wasm.search_input(bytes.length);
        if (input === 0) throw new Error("the links file is too long");
        new Uint8Array(this.wasm.memory.buffer).set(bytes, input);
        const at = this.wasm.search_links(bytes.length);
        if (at === 0) throw new Error("this is no links file for this libfold");
        this.fold = fold;
        fold.links = this;
        this.review = new Int32Array(this.wasm.memory.buffer, at, 1)[0];
    }

    // What a score has to exceed. Among more names, more of them sound like the typed one by chance.
    cutoff(count) {
        return this.review + DOUBLING * Math.max(0, Math.log2(Math.max(1, count) / FITS));
    }

    // The best score of the text with each name.
    scores(text, names) {
        const lines = name => languages(name).map(language => `${language} ${name.replaceAll("\n", " ")}`);
        const typed = lines(text), tried = names.map(lines), all = tried.flat();
        const at = this.wasm.search_scores(this.fold.write([...typed, ...all].join("\n")), typed.length, all.length);
        if (at === 0) throw new Error("fold_match_compare failed");
        const scores = new Int32Array(this.wasm.memory.buffer, at, all.length);
        let next = 0;
        return tried.map(({length}) => Math.max(...scores.subarray(next, next += length)));
    }
}

const languages = text => LETTERS.find(([letters]) => letters.test(text))?.[1] ?? ["en"];

// The kinds of consonants of a text, each with the next: ^s, sl, lm, m$ for Salem.
function pairs(paths) {
    const found = new Set();
    for (const path of paths) {
        const kinds = [...joined(path)].map(letter => KINDS.get(letter)).filter(Boolean);
        const row = ["^", ...kinds.filter((kind, i) => kind !== kinds[i - 1]), "$"];
        row.slice(1).forEach((kind, i) => found.add(row[i] + kind));
    }
    return [...found];
}

// Each text and each of its words, since a typed name can sound like one word of a title.
const parts = texts => [...new Set(texts.map(written).flatMap(text => [text, ...text.split(" ")]).filter(Boolean))];

// Drop ASCII punctuation, as the ascii tokenizer of SQLite would: Wylie writes an apostrophe inside a word.
const clean = word => word.replace(/[\x00-/:-@[-`{-\x7f]/g, "");

// The words of a text in one spelling: the usual one where there is one, and the primary fold elsewhere.
function walk(starting, last, usual) {
    const path = [];
    let starts = false;
    for (let place = 0; place < last;) {
        const choices = starting.get(place);
        const choice = choices.find(c => c.kind & READING && c.used & usual) ?? choices.find(c => c.kind & FOLD) ?? choices[0];
        place = choice.to;
        starts ||= (choice.kind & BREAK) !== 0;
        if (choice.word) {
            path.push({text: choice.word, starts: starts && path.length > 0, character: (choice.kind & CHARACTER) !== 0});
            starts = false;
        }
    }
    return path;
}

// A title as written, without the difference between capitals and small letters.
const written = text => text.normalize("NFC").toLowerCase().replace(/[\s\x1c-\x1f\x85]+/g, " ").replace(/^ | $/g, "");

const joined = path => path.map(word => word.text).join("");

// Each two words with a written break between them, without the break: darkside for The Dark Side.
function neighbours(path) {
    const parts = [];
    for (const word of path) {
        if (word.starts || parts.length === 0) parts.push("");
        parts[parts.length - 1] += word.text;
    }
    return parts.slice(1).map((part, i) => parts[i] + part);
}

// The typed words with and without the breaks between them. Past five words, one break or all of them go.
function groupings(path) {
    const gaps = path.map((_, i) => i).filter(i => i > 0 && !path[i - 1].character && !path[i].character);
    let closed;
    if (gaps.length < 5) {
        closed = Array.from({length: 2 ** gaps.length}, (_, some) => new Set(gaps.filter((_, i) => some >> i & 1)));
    } else {
        closed = [new Set(), ...gaps.map(gap => new Set([gap])), new Set(gaps)];
    }
    return closed.map(close => {
        const words = [];
        path.forEach((word, i) => {
            if (close.has(i)) words[words.length - 1] += word.text;
            else words.push(word.text);
        });
        return words;
    });
}

// Words with what each leads to, and the words that begin with some letters.
class Vocabulary {
    entries = new Map();
    sorted = null;

    at(word) {
        if (!this.entries.has(word)) {
            this.entries.set(word, new Map());
            this.sorted = null;
        }
        return this.entries.get(word);
    }

    forget(word, id) {
        const records = this.entries.get(word);
        records.delete(id);
        if (records.size === 0) {
            this.entries.delete(word);
            this.sorted = null;
        }
    }

    * beginning(letters) {
        this.sorted ??= [...this.entries.keys()].sort();
        let low = 0, high = this.sorted.length;
        while (low < high) {
            const middle = (low + high) >> 1;
            if (this.sorted[middle] < letters) low = middle + 1;
            else high = middle;
        }
        for (; low < this.sorted.length && this.sorted[low].startsWith(letters); low++) {
            yield this.entries.get(this.sorted[low]);
        }
    }
}

export class Index {
    constructor(fold, links = null) {
        this.fold = fold;
        this.links = links;
        this.names = new Map();
        this.words = new Vocabulary(); // Word to record to the fields that hold it.
        this.keys = new Vocabulary(); // Whole title in one word to record to its levels.
        this.parts = new Map(); // Title or word of one to its number, its kinds of consonants and its records.
        this.sounds = new Map(); // Pair of consonants to the parts that have it.
        this.last = 0;
    }

    // Add or replace a record: an id, a title and the other spellings you have for it.
    add(id, title, supplied = []) {
        const own = this.fold.spell(title);
        const others = supplied.map(text => this.fold.spell(text));
        const heard = (this.links ? parts([title, ...supplied]) : [])
            .map(text => [text, pairs(this.fold.spell(text).paths)]);
        this.remove(id); // Only now, so that a text that can't be spelled leaves the old record in place.
        const spelled = own.paths.length > 0 ? joined(own.paths[0]) : title;
        const name = {id, title, size: [...spelled].length, words: new Set(), keys: new Set(), parts: [],
                      complete: own.complete && others.every(other => other.complete)};
        this.names.set(id, name);
        const mark = (where, seen) => (word, bit) => {
            if (word) {
                const records = where.at(word);
                records.set(id, records.get(id) | bit);
                seen.add(word);
            }
        };
        const key = mark(this.keys, name.keys), word = mark(this.words, name.words);
        key(written(title), 1 << WRITTEN);
        own.paths.forEach((path, i) => key(joined(path), 1 << (i > 0 ? SPELLED : PRIMARY)));
        own.whole.forEach(text => key(text, 1 << SPELLED));
        own.tokens.forEach(([text, primary]) => word(text, primary ? TITLE : READINGS));
        own.paths.flatMap(neighbours).forEach(text => word(text, JOINS));
        for (const other of others) {
            [...other.paths.map(joined), ...other.whole].forEach(text => key(text, 1 << SUPPLIED));
            [...other.tokens.map(([text]) => text), ...other.paths.flatMap(neighbours)].forEach(text => word(text, OTHERS));
        }
        for (const [text, kinds] of heard) {
            if (kinds.length === 0) continue;
            if (!this.parts.has(text)) {
                const part = {text, kinds, number: ++this.last, ids: new Set()};
                this.parts.set(text, part);
                for (const pair of kinds) {
                    if (!this.sounds.has(pair)) this.sounds.set(pair, new Set());
                    this.sounds.get(pair).add(part);
                }
            }
            this.parts.get(text).ids.add(id);
            name.parts.push(text);
        }
    }

    remove(id) {
        const name = this.names.get(id);
        name?.words.forEach(word => this.words.forget(word, id));
        name?.keys.forEach(key => this.keys.forget(key, id));
        for (const text of name?.parts ?? []) {
            const part = this.parts.get(text);
            part.ids.delete(id);
            if (part.ids.size === 0) {
                this.parts.delete(text);
                part.kinds.forEach(pair => this.sounds.get(pair).delete(part));
            }
        }
        this.names.delete(id);
    }

    // The records that hold a word in one of the fields, or a word that begins with it.
    holding(word, fields, unfinished) {
        const found = new Set();
        for (const records of unfinished ? this.words.beginning(word) : [this.words.entries.get(word) ?? new Map()]) {
            for (const [id, held] of records) {
                if (held & fields) found.add(id);
            }
        }
        return found;
    }

    // The records that hold the typed words in any order. The last can be unfinished.
    matching(paths, fields, unfinished) {
        const found = new Set();
        for (const words of paths.flatMap(groupings)) {
            const sets = words.map((word, i) => this.holding(word, fields, unfinished && i === words.length - 1));
            const [fewest, ...rest] = sets.sort((a, b) => a.size - b.size);
            fewest.forEach(id => rest.every(set => set.has(id)) && found.add(id));
        }
        return found;
    }

    // Records whose whole title begins with one of the keys.
    beginning(keys) {
        const found = new Set();
        for (const key of keys) {
            for (const records of this.keys.beginning(key)) {
                for (const [id, levels] of records) {
                    if (levels & ~(1 << WRITTEN)) found.add(id);
                }
            }
        }
        return found;
    }

    // The records that sound like the text, as a whole or in one word. Best first.
    sounding(text, kinds) {
        const shared = new Uint8Array(this.last + 1), some = [];
        for (const pair of kinds) this.sounds.get(pair)?.forEach(part => shared[part.number]++ || some.push(part));
        // The names that share the largest part of their consonants with the typed text. Sorting the shares alone is
        // fast and leaves few names to sort.
        const share = part => shared[part.number] / (part.kinds.length + kinds.length);
        const least = Float64Array.from(some, share).sort().at(-NEAREST) ?? 0;
        const near = some.filter(part => share(part) >= least)
            .sort((a, b) => share(b) - share(a) || a.number - b.number).slice(0, NEAREST);
        const cutoff = this.links.cutoff(this.parts.size);
        const found = new Map();
        this.links.scores(text, near.map(part => part.text)).forEach((score, i) => {
            if (score > cutoff) near[i].ids.forEach(id => found.set(id, Math.max(score, found.get(id) ?? score)));
        });
        return [...found].sort(([a, x], [b, y]) => y - x || this.shorter(a, b));
    }

    shorter(a, b) {
        return this.names.get(a).size - this.names.get(b).size || a - b;
    }

    // hits have an id, a title and how: title or spelling for a whole title, words or unfinished for a part of one, or
    // sounds like. Only those have a score, which is higher the more alike the two sound.
    // unchecked counts records outside hits with more spellings than the index holds. One of them could match too.
    search(text, limit = 20) {
        const {paths} = this.fold.spell(text);
        const shorter = (a, b) => this.shorter(a, b);
        const keys = paths.map(joined);
        const best = new Map();
        const note = (key, levels) => this.keys.entries.get(key)?.forEach((held, id) => {
            for (const level of levels) {
                if (held >> level & 1) best.set(id, Math.min(level, best.get(id) ?? level));
            }
        });
        note(written(text), [WRITTEN]);
        keys.forEach(key => note(key, [PRIMARY, SPELLED, SUPPLIED]));

        const hits = new Map();
        const take = (how, ids) => {
            for (const id of ids) {
                if (hits.size < limit && !hits.has(id)) hits.set(id, {id, title: this.names.get(id).title, how: how(id)});
            }
        };
        const bySize = ids => [...ids].sort(shorter);
        take(id => best.get(id) === WRITTEN ? "title" : "spelling",
             [...best.keys()].sort((a, b) => best.get(a) - best.get(b) || shorter(a, b)));
        // The primary fold is closest to what was typed, so its matches come before those of the other spellings.
        const anywhere = TITLE | READINGS | JOINS | OTHERS;
        for (const count of new Set([1, keys.length])) {
            const some = paths.slice(0, count);
            const steps = [
                ["words", () => count === 1 ? this.matching(some, TITLE | JOINS, false) : []],
                ["words", () => this.matching(some, anywhere, false)],
                ["unfinished", () => this.beginning(keys.slice(0, count))],
                ["unfinished", () => this.matching(some, anywhere, true)],
            ];
            for (const [how, find] of steps) {
                if (hits.size < limit) take(() => how, bySize(find()));
            }
        }
        if (this.links && hits.size < limit) {
            for (const [id, score] of this.sounding(written(text), pairs(paths))) {
                if (hits.size < limit && !hits.has(id)) {
                    hits.set(id, {id, title: this.names.get(id).title, how: "sounds like", score});
                }
            }
        }
        let unchecked = 0;
        for (const name of this.names.values()) unchecked += !name.complete && !hits.has(name.id);
        return {hits: [...hits.values()], unchecked};
    }
}

// Lines of names.tsv: a title, then its supplied spellings after tabs.
export function readRecords(text) {
    return text.split(/\r\n?|\n/).filter(line => line && !line.startsWith("#")).map((line, i) => {
        const [title, ...supplied] = line.split("\t");
        return [i + 1, title, supplied.filter(Boolean)];
    });
}
