"""Shares found and their ranges, with every pair of languages counting alike in all that is counted.

A share is the mean over pairs of languages of the share in each. That holds for true pairs above a cutoff, for the
random pairs that set the cutoff, and again in every draw of names, where each share is worked out from the names drawn.
"""

import numpy as np

import run
import sample

RATE = run.RATE


class Even:
    COUNT = 1000
    DEPTH = 50  # Look for a cutoff among this many times the pairs that may pass, and further down if that is too few
    AT_ONCE = 20_000_000

    def __init__(self, pairs: sample.Pairs) -> None:
        langs = np.array([run.LANGUAGES.index(lang) for lang, _ in pairs.labels])
        size = len(run.LANGUAGES)
        numbers = [langs[ends[:, 0]] * size + langs[ends[:, 1]] for ends in (pairs.true, pairs.random)]
        self.keys, true = np.unique(numbers[0], return_inverse=True)
        self.languages = np.column_stack((self.keys // size, self.keys % size))  # Of each pair of languages
        known, owners = np.unique(pairs.owners, return_inverse=True)
        # Sorted by pair of languages, so that each has one stretch
        self.true_order = np.argsort(true, kind="stable")
        self.true_starts = np.flatnonzero(np.r_[True, np.diff(true[self.true_order]) != 0])
        self.groups = owners[pairs.true[self.true_order, 0]]
        self.of_random = np.searchsorted(self.keys, numbers[1])
        self.ends = owners[pairs.random]
        generator = np.random.Generator(np.random.PCG64(1))
        drawn = generator.multinomial(len(known), np.full(len(known), 1 / len(known)), size=self.COUNT)
        self.times = np.concatenate([np.ones((1, len(known))), drawn]).astype(np.float32)
        totals = []
        for number in range(len(self.keys)):
            a, b = self.ends[self.of_random == number].T
            totals.append(np.einsum("ij,ij->i", self.times[:, a], self.times[:, b], dtype=np.float64))
        self.totals = np.column_stack(totals)

    def without(self, language: str) -> np.ndarray:
        return (self.languages != run.LANGUAGES.index(language)).all(1)

    def above(self, order: np.ndarray, kept: np.ndarray, starts: np.ndarray) -> np.ndarray:
        """What these random pairs add to the share that passes, one column for each stretch and one row for each draw."""
        a, b = self.ends[order].T
        where = self.of_random[order]
        with np.errstate(divide="ignore"):
            each = np.where(kept & (self.totals > 0), 1 / self.totals, 0) / (self.totals[:, kept] > 0).sum(1)[:, None]
        out = []
        parts = max(1, len(self.times) * len(order) // self.AT_ONCE)
        for times, share in zip(np.array_split(self.times, parts), np.array_split(each, parts), strict=True):
            out.append(np.add.reduceat(times[:, a] * times[:, b] * share[:, where], starts, axis=1))
        return np.concatenate(out)

    def cutoffs(self, random: np.ndarray, kept: np.ndarray | None = None) -> np.ndarray:
        """The lowest score with no more than RATE of the random pairs of each draw above it."""
        kept = np.ones(len(self.keys), bool) if kept is None else kept
        depth, lowest = self.DEPTH, random.min()
        while True:
            floor = run.cutoff(random, RATE * depth) if RATE * depth < 1 else lowest
            depth *= 4
            top = np.flatnonzero(random > floor)
            if not len(top):  # A score can be so common that none lies above the floor.
                if floor == lowest:
                    return np.full(len(self.times), lowest)
                continue
            top = top[np.argsort(-random[top], kind="stable")]
            starts = np.flatnonzero(np.r_[True, np.diff(random[top]) != 0])
            over = np.cumsum(self.above(top, kept, starts), axis=1) > RATE
            # Where too few pairs lie above the floor, the cutoff is further down, unless nothing is.
            if over[:, -1].all() or floor == lowest:
                return np.where(over[:, -1], random[top][starts][over.argmax(1)], floor)

    def passing(self, random: np.ndarray, limit: int) -> np.ndarray:
        """How many of a million random pairs exceed a cutoff that was fixed before."""
        order = np.flatnonzero(random > limit)
        if not len(order):
            return np.zeros(len(self.times))
        return 1e6 * self.above(order, np.ones(len(self.keys), bool), np.zeros(1, int))[:, 0]

    def found(self, true: np.ndarray, cutoffs: np.ndarray, part: np.ndarray | None = None) -> np.ndarray:
        """The share of true pairs above the cutoff of each draw, for each pair of languages."""
        true = true[self.true_order]
        weight = np.ones(len(true), np.float32) if part is None else part[self.true_order].astype(np.float32)
        out = []
        for times, limits in zip(np.array_split(self.times, 40), np.array_split(cutoffs, 40), strict=True):
            shares = times[:, self.groups] * weight
            totals = np.add.reduceat(shares, self.true_starts, axis=1, dtype=np.float64)
            shares *= true > limits[:, None]
            with np.errstate(invalid="ignore"):
                out.append(np.add.reduceat(shares, self.true_starts, axis=1, dtype=np.float64) / totals)
        return np.concatenate(out)


def points(found: np.ndarray, rival: np.ndarray | float = 0.0, kept: np.ndarray | slice = slice(None)) -> list[float]:
    """The mean over pairs of languages in points, with its 95 percent range. Nothing is rounded here."""
    means = 100 * np.nanmean((found - rival)[:, kept], axis=1)
    return [float(x) for x in (means[0], *np.nanpercentile(means[1:], [2.5, 97.5]))]
