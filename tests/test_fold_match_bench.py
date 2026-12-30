"""The match test's own rules: items are never divided, junk never reaches the learning, and the scorer adds up."""

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools" / "matchbench"))

try:
    import numpy as np
except ImportError as error:
    raise unittest.SkipTest("the match test needs numpy") from error

import collect
import engine
import readings
import run
import sample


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


class ScoreTest(unittest.TestCase):
    def test_words(self) -> None:
        self.assertEqual(readings.words("Müller-Lüdenscheidt"), "muller ludenscheidt")
        self.assertEqual(readings.words("O'Connor"), "oconnor")
        self.assertEqual(readings.words("東京 tokyo"), "")

    def test_cutoff_allows_the_share_asked_for(self) -> None:
        scores = np.arange(10_000)
        self.assertEqual((scores > run.cutoff(scores, 1e-2)).sum(), 100)
        self.assertLessEqual((np.zeros(100) > run.cutoff(np.zeros(100, np.int32), 1e-2)).sum(), 1)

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


if __name__ == "__main__":
    unittest.main()
