#!/usr/bin/env python3
"""Makes src/data/english/words.txt from the SCOWL word lists.

  npm pack wordlist-english@1.2.1 && tar xzf wordlist-english-1.2.1.tgz
  python3 -I tools/english/make_english_words.py package names.tsv

SCOWL (http://wordlist.aspell.net, Copyright 2000-2016 Kevin Atkinson, see
THIRD_PARTY_NOTICES.md) sorts words by how common they are: size 10 is the most
common. Sizes up to 60 are used. One "word size" line each, sorted by word,
lower case, letters only.

Names written in Latin letters (YouTube, iPhone) are not in SCOWL. They come
from the dictionary that mio ships (Mozc, SudachiDict and the other sources in
THIRD_PARTY_NOTICES.md): names.tsv is the output of

  bazel-bin/evaluation/sakiyomi/typo_lab --data_file=<data set> --dump_latin

(written form, reading, cost). Their lines have the written form at the end:
"youtube 40 YouTube".
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "..", "src", "data")
SIZES = (10, 20, 35, 40, 50, 55, 60)


LETTERS = {
    "a": "えー", "b": "びー", "c": "しー", "d": "でぃー", "e": "いー",
    "f": "えふ", "g": "じー", "h": "えいち", "i": "あい", "j": "じぇー",
    "k": "けー", "l": "える", "m": "えむ", "n": "えぬ", "o": "おー",
    "p": "ぴー", "q": "きゅー", "r": "あーる", "s": "えす", "t": "てぃー",
    "u": "ゆー", "v": "ぶい", "w": "だぶりゅー", "x": "えっくす", "y": "わい",
    "z": "ぜっと",
}


def names(path, words):
  """lower case -> (size, written form) of the names not in `words`, and the
  written forms of words that the dictionary only writes with capitals."""
  best = {}
  forms = {}  # lower case -> {written form: cost}
  with open(path, encoding="utf-8") as f:
    for line in f:
      value, reading, cost = line.rstrip("\n").split("\t")
      lower = value.lower()
      if not 2 <= len(lower) <= 16:
        continue
      seen = forms.setdefault(lower, {})
      seen[value] = min(int(cost), seen.get(value, 1 << 30))
      if len(lower) < 3 or lower in words:
        continue
      spelled = reading == "".join(LETTERS[c] for c in lower)
      size = 55 if spelled else 40 if int(cost) <= 10800 else 50
      # The usual way to write it: the cheapest, then the one with both cases.
      rank = (int(cost), value.isupper() or value.islower(), value)
      if lower not in best or rank < best[lower][0]:
        best[lower] = (rank, size, value)
  capital = {}
  for word, seen in forms.items():
    # The most common words stay as typed (yes, it, line).
    if words.get(word, 0) >= 35:
      value = min(seen, key=lambda v: (
          seen[v] + (1500 if v.isupper() and len(v) > 3 else 0), v))
      if value != word and seen[value] + 1000 < seen.get(word, 1 << 30):
        capital[word] = value
  # OK, ID: two letters that are a word, though not one of the smallest (is,
  # at), and that Japanese text really writes with capitals.
  common = {w: v for w, seen in forms.items()
            if len(w) == 2 and words.get(w, 0) > 10
            for v in (w.upper(),)
            if seen.get(v, 1 << 30) <= min(4500, *seen.values())}
  return ({w: (s, value) for w, (_, s, value) in best.items()}, capital,
          common)


def main():
  words = {}
  for size in SIZES:
    for variant in ("english", "american", "british"):
      path = os.path.join(sys.argv[1], "%s-words-%d.json" % (variant, size))
      with open(path, encoding="utf-8") as f:
        for word in json.load(f):
          word = word.lower()
          if re.fullmatch("[a-z]{2,16}", word):
            words.setdefault(word, size)
  found, capital, common = names(sys.argv[2], words)
  for word, value in common.items():
    words[word] = 20
    capital[word] = value
  lines = []
  for word, size in words.items():
    shown = " " + capital[word] if word in capital else ""
    lines.append("%s %d%s\n" % (word, size, shown))
  for word, (size, value) in found.items():
    shown = "" if value == word else " " + value
    lines.append("%s %d%s\n" % (word, size, shown))
  lines.sort(key=lambda line: line.split(" ")[0])
  out = os.path.join(DATA, "english", "words.txt")
  with open(out, "w", encoding="ascii", newline="\n") as f:
    f.writelines(lines)
  print("%d words, %d bytes" % (len(lines), os.path.getsize(out)))


if __name__ == "__main__":
  main()
