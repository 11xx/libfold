"""The links files are the ones that data/LINKS.md describes, and the pages that use them show what really happens."""

import hashlib
import os
import pathlib
import re
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
LINKS = ROOT / "data" / "links"
CC = os.environ.get("CC") or "cc"
STRICT = ["-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-Werror", f"-I{ROOT / 'include'}"]


def match(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run([ROOT / "build/fold-cli", "--match", *args], capture_output=True, text=True, check=False)


def blocks(page: str) -> list[tuple[str, str]]:
    """Every block of code with its language, in order."""
    return re.findall(r"^```(\w+)\n(.*?)^```$", (ROOT / page).read_text(encoding="utf-8"), re.M | re.S)


def shown(page: str) -> list[tuple[str, str]]:
    """Every shell block that is followed by what it prints."""
    found = blocks(page)
    return [(code, out) for (kind, code), (after, out) in zip(found, found[1:]) if (kind, after) == ("sh", "text")]


class LinksFiles(unittest.TestCase):
    def test_hashes(self) -> None:
        rows = re.findall(r"^\| `(links\.\w+)` \| ([\d,]+) \| `(\w{64})` \|$", (ROOT / "data/LINKS.md").read_text(), re.M)
        files = [(p.name, f"{p.stat().st_size:,}", hashlib.sha256(p.read_bytes()).hexdigest()) for p in LINKS.iterdir()]
        self.assertEqual(sorted(rows), sorted(files))

    def test_pages_show_what_happens(self) -> None:
        program = next(code for kind, code in blocks("docs/matching.md") if kind == "c")
        with tempfile.TemporaryDirectory() as folder:
            place = pathlib.Path(folder)
            for name in ("build", "data", "include"):
                (place / name).symlink_to(ROOT / name)
            (place / "compare.c").write_text(program, encoding="utf-8")
            for page, least in (("docs/matching.md", 3), ("README.md", 1)):
                examples = shown(page)
                self.assertGreaterEqual(len(examples), least, page)
                for code, out in examples:
                    with self.subTest(page=page, code=code):
                        ran = subprocess.run(["sh", "-ec", code], cwd=place, capture_output=True, text=True, check=False)
                        self.assertEqual((ran.stdout, ran.stderr), (out, ""))

    def test_programs_of_the_page_have_no_warnings(self) -> None:
        for kind, code in blocks("docs/matching.md"):
            if kind == "c":
                with self.subTest(code=code[:60]):
                    subprocess.run([CC, *STRICT, "-fsyntax-only", "-x", "c", "-"], input=code, text=True, check=True)

    def test_languages_of_the_page(self) -> None:
        listed = re.search(r"Both links files know (\d+) languages: ([a-z\s]+)\.", (ROOT / "docs/matching.md").read_text(encoding="utf-8"))
        for language, code in (("sv", 0), ("sv-SE", 2)):
            with self.subTest(language=language):
                found = match("people", language, "a", "en", "a")
                self.assertEqual(found.returncode, code)
                self.assertEqual(found.stderr.split("only know ")[1].split(), listed[2].split())
        self.assertEqual(len(listed[2].split()), int(listed[1]))


class MatchCommand(unittest.TestCase):
    def test_kinds_have_their_own_cutoffs(self) -> None:
        tokyo = ("ja", "東京", "en", "Tokyo")
        self.assertEqual(match("places", *tokyo).stdout.splitlines(), [
            "review: score 364, review above 237, match above 510", "  東京 = Tokyo  +386  東>To 京>kyo"])
        self.assertIn("review above 240, match above 692", match("people", *tokyo).stdout)

    def test_a_language_that_the_links_lack(self) -> None:
        found = match("people", "sr", "Новак Ђоковић", "ja", "ノバク・ジョコビッチ")
        self.assertEqual((found.returncode, found.stdout.split(":")[0]), (0, "match"))
        self.assertIn("'sr' by the general row", found.stderr)

    def test_parts_in_another_order_than_written(self) -> None:
        self.assertIn("  ใหม่ = mai  +242  ม่>m ให>ai\n", match("people", "th", "ใหม่", "en", "mai").stdout)

    def test_a_comma_is_no_part_of_a_name(self) -> None:
        self.assertIn("  محمد = Muhammad ", match("people", "ar", "محمد،علي", "en", "Ali Muhammad").stdout)

    def test_no_reading(self) -> None:
        self.assertEqual(match("people", "en", "!!", "ru", "Иван").stdout, "review: a name could not be read\n")

    def test_wrong_arguments(self) -> None:
        for args in ((), ("people", "en", "a", "ru"), ("people", "en", "a", "ru", "a", "b"), ("words", "en", "a", "ru", "a")):
            with self.subTest(args=args):
                refused = match(*args)
                self.assertEqual((refused.returncode, refused.stdout), (2, ""))
                self.assertNotEqual(refused.stderr, "")


if __name__ == "__main__":
    unittest.main()
