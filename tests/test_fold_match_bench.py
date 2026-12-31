"""The match test's own rules: items are never divided, junk never reaches the learning, and the scorer adds up."""

import argparse
import hashlib
import struct
import sys
import tempfile
import unittest
from collections import Counter
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "matchbench"))

try:
    import numpy as np
except ImportError as error:
    raise unittest.SkipTest("the match test needs numpy") from error

import collect
import cutoffs
import engine
import even
import gate
import japanese_names
import learn_files
import misses
import new_languages
import readings
import run
import sample
import trial
import wikidata


def person(name: str, **labels: str) -> sample.Item:
    return sample.Item(name, "person", "test", {lang.replace("_", "-"): text for lang, text in labels.items()})


def crowd(count: int) -> list[sample.Item]:
    """Items that share a Russian spelling two by two."""
    letters = [chr(ord("a") + n // 26) + chr(ord("a") + n % 26) for n in range(count)]
    return [person(f"i{n}", en=f"name{letters[n]}", ru=f"r{letters[n // 2]}") for n in range(count)]


class CollectTest(unittest.TestCase):
    def test_gettext(self) -> None:
        data = b"""#. (Moon); Nicholas
msgctxt "crater"
msgid "Coper"
"nicus"
msgstr "\xd0\x9a\\"\\n"

#, fuzzy
msgid "a"
msgstr "b"
"""
        self.assertEqual(collect.read_po(data), [("crater", "Copernicus", 'К"\n', "(Moon); Nicholas")])

    def test_spelling_in_its_own_script(self) -> None:
        self.assertEqual(collect.clean("ru", "Киев (город)"), "Киев")
        self.assertEqual(collect.clean("ru", "Kiev"), "")
        self.assertEqual(collect.clean("en", "Area 51"), "")

    def test_romaji(self) -> None:
        for kana, typed in (("とうきょう", "tokyo"), ("ざっし", "zasshi"), ("まっちゃ", "matcha")):
            self.assertEqual(collect.romaji(kana), typed)


class JapaneseNamesTest(unittest.TestCase):
    def test_a_name_is_split_where_its_parts_are_common(self) -> None:
        people = {
            ("鈴木一郎", "すずき", "いちろう"): 2,
            ("鈴木花子", "すずき", "はなこ"): 0,
            ("佐藤花子", "さとう", "はなこ"): 0,
            ("佐藤はるか", "さとう", "はるか"): 0,
        }
        families, givens = japanese_names.split_names(people, {})
        self.assertEqual(
            {name: dict(sounds) for name, sounds in families.items()}, {"鈴木": {"すずき": 2}, "佐藤": {"さとう": 2}}
        )
        self.assertEqual(set(givens), {"一郎", "花子", "はるか"})
        self.assertEqual(max(japanese_names.usual_kanji(givens)[2]["子"].items(), key=lambda item: item[1])[0], "こ")

    def test_a_name_that_occurs_once_is_split_by_the_sounds_of_its_kanji(self) -> None:
        kanji = japanese_names.with_voiced({"小": {"お"}, "浜": {"はま"}, "維": {"これ"}, "人": {"ひと"}})
        families, givens = japanese_names.split_names({("小浜維人", "おばま", "これひと"): 0}, kanji)
        self.assertEqual((list(families), list(givens)), (["小浜"], ["維人"]))
        self.assertEqual(japanese_names.places_to_split("一ノ瀬維人", 0), [])

    def test_a_sound_that_the_kanji_lack_needs_more_people(self) -> None:
        def kept(kanji: str, people: int) -> list[list[str]]:
            counts = {"信": Counter({"まこと": people, "x": 1, "y": 1}), "郎右衛門": Counter({"はちろうえもん": 9})}
            none = {f"given_{name}": {} for name in ("initials", "medials", "finals")}
            return japanese_names.rows(counts, "given", 3, {}, none, {"信": {kanji}})

        self.assertEqual(kept("まこと", 2), [["信", "まこと"]])
        self.assertEqual(kept("しん", 2), [])
        self.assertEqual(kept("しん", 3), [["信", "まこと"]])

    def test_a_break_keeps_two_vowels_apart(self) -> None:
        kanji = {"井": {"い"}, "上": {"うえ"}, "の": {"の"}, "溝": {"みぞ"}}
        self.assertEqual(japanese_names.with_breaks("溝上", "みぞうえ", kanji), "みぞ.うえ")
        self.assertEqual(japanese_names.with_breaks("井上", "いうえ", kanji), "いうえ")


class SampleTest(unittest.TestCase):
    def test_a_shared_spelling_keeps_items_together(self) -> None:
        items = crowd(400)
        sample.divide(items)
        for a, b in zip(items[::2], items[1::2], strict=True):
            self.assertEqual((a.group, a.part), (b.group, b.part))
        self.assertEqual({item.part for item in items}, {name for name, _ in sample.PARTS})

    def test_random_pairs_never_share_a_group(self) -> None:
        items = crowd(60)
        sample.divide(items)
        found = sample.pairs(items, 10, 500)
        group = {(lang, text): item.group for item in items for lang, text in item.labels.items()}
        for a, b in found.random.tolist():
            self.assertNotEqual(group[found.labels[a]], group[found.labels[b]])
        for a, b in found.true.tolist():
            self.assertEqual(group[found.labels[a]], group[found.labels[b]])


    def test_names_without_plain_letters_are_no_neighbours(self) -> None:
        items = [person("a", en="Ødsted"), person("b", en="Ærø"), person("c", en="Anna"), person("d", en="Hanna")]
        sample.divide(items)
        near = {name: [item.name for item in found] for name, found in sample.neighbours(items).items()}
        self.assertEqual(near, {"a": [], "b": [], "c": ["d"], "d": ["c"]})

    def test_a_letter_like_o_with_a_stroke_leaves_the_other_words(self) -> None:
        self.assertEqual(trial.english_words({"en": "Hans Christian Ørsted"}), {"hans", "christian"})


class DrawsTest(unittest.TestCase):
    def test_a_cutoff_can_lie_far_below_a_tied_score(self) -> None:
        labels = [("de" if i % 2 else "ru", str(i)) for i in range(20)]
        generator = np.random.default_rng(3)
        ends = np.column_stack((2 * generator.integers(10, size=10_000), 2 * generator.integers(10, size=10_000) + 1))
        ends = ends[ends[:, 0] // 2 != ends[:, 1] // 2]
        true = np.array([[2 * i, 2 * i + 1] for i in range(10)], np.int32)
        owners = np.arange(20) // 2
        draws = run.Draws([sample.Pairs(labels, true, ends, true, np.arange(10), owners)])
        limits = draws.cutoffs(np.where(ends[:, 0] == 0, 99, 7))
        absent = draws.times[:, 0] == 0
        self.assertGreater(absent.sum(), 100)
        self.assertEqual(set(limits[absent].tolist()), {7})
        self.assertEqual(set(limits[~absent].tolist()), {99})


class CutoffsTest(unittest.TestCase):
    def test_a_name_without_english_is_like_no_other(self) -> None:
        items = [person("a", en="Anna", ru="Анна"), person("b", en="Hanna", ru="Ханна")]
        items += [person("c", de="Eva", ru="Ева"), person("d", de="Udo", ru="Удо")]
        sample.divide(items)
        labels: dict[tuple[str, str], int] = {}
        near = cutoffs.lookalikes(items, labels)
        self.assertEqual({t for (lang, t), i in labels.items() if i in near and lang == "ru"}, {"Анна", "Ханна"})

    def test_the_gate_reads_the_cutoffs_of_a_file(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "links"
            ends = struct.pack("<8s2i8s2i", b"people", 1, 2, b"places", 3, 4)
            path.write_bytes(bytes(40) + ends)
            self.assertEqual(gate.file_cutoffs(path), {"people": (1, 2), "places": (3, 4)})


class EvenTest(unittest.TestCase):
    def test_every_pair_of_languages_counts_alike_in_every_draw(self) -> None:
        generator = np.random.Generator(np.random.PCG64(5))
        labels = [(lang, f"{lang}{i}") for i in range(40) for lang in ("de", "ja", "ru")]
        owners = np.array([i for i in range(40) for _ in range(3)], np.int32)
        true = np.array([(3 * i, 3 * i + 1) for i in range(40)] + [(3 * i, 3 * i + 2) for i in range(8)], np.int32)
        ends = generator.integers(40, size=(30000, 2))
        ends = ends[ends[:, 0] != ends[:, 1]]
        random = np.column_stack((3 * ends[:, 0], 3 * ends[:, 1] + np.where(np.arange(len(ends)) % 9 == 0, 2, 1)))
        pairs = sample.Pairs(labels, true, random.astype(np.int32), true, true[:, 0] // 3, owners)
        with mock.patch.object(even.Even, "COUNT", 20), mock.patch.object(even, "RATE", 0.01):
            draws = even.Even(pairs)
            scores = generator.integers(500, size=len(random))
            hits = generator.integers(400, 520, size=len(true))
            limits = draws.cutoffs(scores)
            found = draws.found(hits, limits)
            # A score of two values, one of them too common to be the cutoff
            self.assertEqual(set(draws.cutoffs((scores > 300).astype(int))), {1})
            # Few enough pass in some draws that the lowest score will do
            self.assertEqual(set(draws.cutoffs((scores > 494).astype(int))), {0, 1})
            whole = np.mean([(scores[draws.of_random == i] > 490).mean() for i in (0, 1)])
            self.assertAlmostEqual(draws.passing(scores, 490)[0], 1e6 * whole, places=0)
        rare = np.arange(len(true)) >= 40
        for times, limit, row in zip(draws.times, limits, found, strict=True):

            def passing(score: int) -> float:
                weights = times[ends[:, 0]] * times[ends[:, 1]]
                parts = (np.arange(len(ends)) % 9 == 0) == np.array([[False], [True]])
                return float(np.mean([weights[part & (scores > score)].sum() / weights[part].sum() for part in parts]))

            self.assertLessEqual(passing(limit), 0.01)
            self.assertGreater(passing(limit - 1), 0.01)
            for part, value in zip((~rare, rare), row, strict=True):
                weights = times[draws.groups]
                order = part[draws.true_order]
                expected = (weights * (hits[draws.true_order] > limit))[order].sum() / weights[order].sum()
                self.assertAlmostEqual(value, expected, places=5)

    def test_scores_that_are_all_equal_give_a_cutoff(self) -> None:
        labels = [("de", "a"), ("ru", "b"), ("de", "c"), ("ru", "d")]
        ends = np.tile(np.array([[0, 3], [2, 1]], np.int32), (5000, 1))
        true = np.array([[0, 1], [2, 3]], np.int32)
        pairs = sample.Pairs(labels, true, ends, true, np.array([0, 1]), np.array([0, 0, 1, 1], np.int32))
        with mock.patch.object(even.Even, "COUNT", 20):
            draws = even.Even(pairs)
            for score in (0, -7):
                limits = draws.cutoffs(np.full(len(ends), score, np.int32))
                self.assertEqual(limits.tolist(), [score] * 21)
                self.assertEqual(np.nansum(draws.found(np.full(2, score), limits)), 0)

    def test_wins_and_losses_that_cancel_leave_no_range(self) -> None:
        found = np.array([[1.0, 0.0], [1.0, 0.0], [np.nan, 0.0]])
        self.assertEqual(even.points(found[:2], 1 - found[:2]), [0, 0, 0])


class WikidataTest(unittest.TestCase):
    def test_a_last_word_with_a_letter_of_its_own_is_kept(self) -> None:
        for name, last in (("Łucja Smith", "smith"), ("Lech Wałęsa", "wałesa"), ("Conan O’Brien", "obrien"), ("", "")):
            self.assertEqual(wikidata.last_word(person("a", en=name)), last)

    def test_a_revision_that_is_gone_is_left_out(self) -> None:
        rows = [wikidata.Row("person", item, item) for item in (1, 2)]
        entity = ({"en": "Ada Lovelace", "ru": "Ада Лавлейс"}, [])
        with (
            tempfile.TemporaryDirectory() as folder,
            mock.patch.object(wikidata, "at_revisions", return_value={1: entity}),
        ):
            self.assertEqual(list(wikidata.fetch(rows, Path(folder))), ["wikidata:Q1"])

    def test_kinds(self) -> None:
        classes = {"person": {"Q5"}, "title": {"Q11424"}, "place": {"Q515"}}
        for known, kinds in (
            ({"class": {"Q5"}, "kana": {"x"}}, ["person", "Japanese person"]),
            ({"class": {"Q515"}, "en": {"Lachin"}}, ["place"]),
            ({"class": {"Q515"}, "en": {"New York"}}, []),
            ({"class": {"Q515"}}, []),
            ({"parent": {"Q1"}, "en": {"pizza"}}, ["word"]),
            ({"parent": {"Q1"}, "en": {"Baroque"}}, []),
            ({}, []),
        ):
            self.assertEqual(wikidata.kinds(known, classes), kinds)

    def test_spellings(self) -> None:
        entity = {
            "labels": {code: {"value": text} for code, text in {"ja": "福田康夫", "en": "Fukuda, Yasuo"}.items()},
            "claims": {
                "P1814": [
                    {"rank": rank, "mainsnak": {"datavalue": {"value": kana}}}
                    for rank, kana in (("normal", "あ"), ("preferred", "ふくだ やすお"))
                ]
            },
        }
        named = wikidata.named(entity)
        self.assertEqual(wikidata.spellings("person", named), {"ja": "福田康夫"})
        self.assertEqual(wikidata.spellings("Japanese person", named), {"ja": "福田康夫", "ja-Latn": "fukuda yasuo"})
        self.assertEqual(wikidata.named({"labels": [], "claims": []}), ({}, []))

    def test_a_sealed_sample_has_nothing_from_the_archives(self) -> None:
        labels = {1: "Isaac Newton", 2: "Ada Lovelace", 3: "Marie Curie"}
        rows = [wikidata.Row("person", item, item) for item in labels]
        known = {item: ({"en": text, "ru": "Имя " + "абв"[item - 1]}, []) for item, text in labels.items()}
        archives = [person("crater:Newton", en="Newton", ru="Ньютон"), person("x", en="Other", ru="Имя б")]
        with tempfile.TemporaryDirectory() as cache:
            path = Path(cache) / "test.items"
            wikidata.add_to_cache(Path(cache), {item: (item, entity) for item, entity in known.items()})
            collect.write(wikidata.spelled(rows, known), path)
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            listed = [f"{row.kind}\tQ{row.item}\t{row.revision}" for row in rows]
            path.write_text("\n".join([f"hash: {digest}", *listed]) + "\n", encoding="utf-8")
            kept = wikidata.sealed(path, Path(cache), archives)
            self.assertEqual([item.name for item in kept], ["wikidata:Q3"])
            path.write_text("\n".join(["hash: 0", *listed]) + "\n", encoding="utf-8")
            with self.assertRaises(SystemExit):
                wikidata.sealed(path, Path(cache), archives)
        self.assertEqual(archives[0].part, "")


class ScoreTest(unittest.TestCase):
    def test_words(self) -> None:
        self.assertEqual(readings.words("Müller-Lüdenscheidt"), "muller ludenscheidt")
        self.assertEqual(readings.words("O'Connor"), "oconnor")
        self.assertEqual(readings.words("東京 tokyo"), "")

    def test_cutoff_allows_the_share_asked_for(self) -> None:
        scores = np.arange(10_000)
        self.assertEqual((scores > run.cutoff(scores, 1e-2)).sum(), 100)
        self.assertLessEqual((np.zeros(100) > run.cutoff(np.zeros(100, np.int32), 1e-2)).sum(), 1)

    def test_each_draw_sets_its_own_cutoff(self) -> None:
        items = crowd(60)
        sample.divide(items)
        pairs = sample.pairs(items, 40, 30_000, close=False)
        generator = np.random.Generator(np.random.PCG64(5))
        true, random = generator.integers(300, 420, len(pairs.true)), generator.integers(0, 400, len(pairs.random))
        with mock.patch.multiple(run.Draws, COUNT=6, DEPTH=20), mock.patch.object(run, "RATE", 1e-2):
            draws = run.Draws([pairs])
            found = draws.cutoffs(random)
            self.assertEqual(found[0], run.cutoff(random, 1e-2))
            for times, limit in zip(draws.times, found, strict=True):
                # Slowly: repeat every pair as often as its two groups were drawn.
                often = np.prod([times[ends] for ends in draws.ends.T], axis=0).astype(int)
                self.assertEqual(limit, run.cutoff(np.repeat(random, often), 1e-2))
            hits = draws.hits(true, random)
            shares = draws.times[1:, draws.groups] * draws.weights
            means = [100 * np.average(hit, weights=weights) for hit, weights in zip(hits[1:], shares, strict=True)]
            low, high = np.percentile(means, [2.5, 97.5])
            expected = [100 * np.average(hits[0], weights=draws.weights), low, high]
            np.testing.assert_allclose(draws.points(hits), expected, atol=0.01)
            self.assertEqual(draws.gain(hits, hits), [0, 0, 0])
            often = np.array([np.prod([times[ends] for ends in draws.ends.T], axis=0) for times in draws.times])
            rates = 1e6 * (often * (random > 390)).sum(1) / often.sum(1)
            expected = [rates[0], *np.percentile(rates[1:], [2.5, 97.5])]
            np.testing.assert_allclose(draws.passing(random, 390), expected, atol=0.1)

    def test_learned_links_and_costs(self) -> None:
        with tempfile.TemporaryDirectory() as build:
            lib = engine.library(Path(build))
            names = [a + b + c for a in ("ka", "lo", "mi") for b in ("ta", "ru", "ne") for c in ("s", "n", "do", "pi")]
            other = [name.replace("k", "g").replace("t", "d") for name in names]
            labels = [("en", n) for n in names] + [("ru", o) for o in other]
            true = np.array([(i, i + len(names)) for i in range(len(names))], np.int32)
            found = [[n] for n in names] + [[o, "zzz"] for o in other]
            texts = engine.Texts(labels, found, ["en", "ru"])
            links = engine.train(lib, texts, true, ["en", "ru"])
            again = engine.train(lib, texts, true, ["en", "ru"])
            self.assertEqual(links.digest(), again.digest())
            wrong = np.column_stack((true[:, 0], np.roll(true[:, 1], 13))).astype(np.int32)
            right_scores, wrong_scores = (engine.score(lib, texts, p, links) for p in (true, wrong))
            self.assertGreater(np.mean(right_scores > wrong_scores), 0.95)
            ranks = engine.learn_ranks(lib, texts, true, links)
            self.assertGreater(ranks[1][0], ranks[1][1])
            engine.set_costs(texts, ranks)
            first = texts.text_start[len(names)]
            self.assertGreater(texts.cost[first + 1], texts.cost[first])


class NewLanguageTest(unittest.TestCase):
    """What a language learns from when most of its names are withheld."""

    def setUp(self) -> None:
        self.kinds = {f"i{n}": "person" if n % 2 else "place" for n in range(40)}
        self.labels = [
            (name, "0", lang, [text])
            for n, name in enumerate(self.kinds)
            for lang, text in (("en", "abab"), ("ja", "qa"), ("ru", "aba"))
            if lang != "ja" or n % 4 < 2
        ]

    def test_restored_names(self) -> None:
        small, large = (new_languages.lessons(self.kinds, self.labels, ("ja",), size, 0) for size in (4, 8))
        self.assertLess(small, large)
        self.assertEqual(Counter(self.kinds[name] for name, _ in large), {"person": 4, "place": 4})
        self.assertLessEqual(large, {(name, lang) for name, _, lang, _ in self.labels})
        self.assertNotEqual(small, new_languages.lessons(self.kinds, self.labels, ("ja",), 4, 1))

    def test_a_sparse_language_has_every_spelling(self) -> None:
        usual = misses.vocabulary([label for label in self.labels if label[2] != "ja"], 4)
        found = misses.sparse_vocabulary(self.labels, ("ja", "und"), 4)
        rows = [line.split("\t") for line in found.splitlines()]
        self.assertEqual("".join(line for line in found.splitlines(True) if line[:2] in ("en", "ru")), usual)
        counts = {lang: {row[1]: int(row[3]) for row in rows if row[0] == lang} for lang in ("ja", "und")}
        self.assertEqual(counts["ja"], {"a": 20, "ab": 0, "b": 0, "ba": 0, "q": 20})
        self.assertEqual(counts["und"], {"a": 0, "ab": 0, "b": 0, "ba": 0})

    def test_links_files_help_a_language_with_few_names(self) -> None:
        with mock.patch.object(learn_files, "FEW", 20):
            rows = [line.split("\t") for line in learn_files.vocabulary(self.labels, True).splitlines()]
            counts = Counter(row[0] for row in rows)
            self.assertEqual(counts, {"en": 4, "ja": 5, "ru": 4, "und": 4})
        with mock.patch.object(learn_files, "FEW", 0):
            self.assertEqual(learn_files.vocabulary(self.labels, False), misses.vocabulary(self.labels, 0))

    def test_a_work_folder_serves_one_set_of_names(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            new_languages.claim(work, self.labels)
            new_languages.claim(work, self.labels)
            with self.assertRaises(SystemExit):
                new_languages.claim(work, self.labels[1:])
        with tempfile.TemporaryDirectory() as folder:
            links = Path(folder) / "inside all" / "links.full"
            links.parent.mkdir()
            links.touch()
            with self.assertRaises(SystemExit):
                new_languages.claim(Path(folder), self.labels)

    def test_other_names_are_refused(self) -> None:
        args = argparse.Namespace(items=Path(), learned=Path())
        with mock.patch.object(learn_files, "names_learned", return_value=crowd(4)), self.assertRaises(SystemExit):
            new_languages.taught(args)

    def test_the_control_has_the_cutoffs_of_the_gate(self) -> None:
        self.assertEqual(learn_files.cutoffs_of("full", raised=False), [240, 564, 237, 510])
        self.assertEqual(learn_files.cutoffs_of("full"), [240, 692, 237, 510])

    def test_every_pair_of_languages_has_as_many_random_pairs(self) -> None:
        items = crowd(60)
        sample.divide(items)
        for i, item in enumerate(items):
            item.kind = "place"
            if i % 5 == 0:
                item.labels["de"] = item.labels["en"] + "x"
        with mock.patch.object(new_languages, "RANDOM", 2_000):
            pairs = new_languages.draw_pairs(new_languages.Test("Ukrainian", "place", 0), items)
        true, rand = (
            Counter(tuple(pairs.labels[i][0] for i in pair) for pair in ends) for ends in (pairs.true, pairs.random)
        )
        self.assertGreater(len(set(true.values())), 1)
        self.assertEqual(len(set(rand.values())), 1)

    def test_pairs_of_some_languages(self) -> None:
        items = crowd(60)
        sample.divide(items)
        for item in items:
            item.labels["de"] = item.labels["en"] + "x"
        pairs = sample.pairs(items, 40, 2_000, close=False, among=lambda a, b: "ru" in (a, b))
        langs = {tuple(sorted(pairs.labels[i][0] for i in pair)) for pair in (*pairs.true, *pairs.random)}
        self.assertEqual(langs, {("de", "ru"), ("en", "ru")})


if __name__ == "__main__":
    unittest.main()
