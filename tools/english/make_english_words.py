#!/usr/bin/env python3
"""Makes src/data/english/words.txt from the SCOWL word lists.

  npm pack wordlist-english@1.2.1 && tar xzf wordlist-english-1.2.1.tgz
  python3 -I tools/english/make_english_words.py package names.tsv

SCOWL (http://wordlist.aspell.net, Copyright 2000-2016 Kevin Atkinson, see
THIRD_PARTY_NOTICES.md) sorts words by how common they are: size 10 is the most
common. Sizes up to 55 are used, plus the computer words that this project
already had (src/data/continuation/english_words.inc). One "word size" line
each, sorted by word, lower case, letters only.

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
SIZES = (10, 20, 35, 40, 50, 55)


LETTERS = {
    "a": "えー", "b": "びー", "c": "しー", "d": "でぃー", "e": "いー",
    "f": "えふ", "g": "じー", "h": "えいち", "i": "あい", "j": "じぇー",
    "k": "けー", "l": "える", "m": "えむ", "n": "えぬ", "o": "おー",
    "p": "ぴー", "q": "きゅー", "r": "あーる", "s": "えす", "t": "てぃー",
    "u": "ゆー", "v": "ぶい", "w": "だぶりゅー", "x": "えっくす", "y": "わい",
    "z": "ぜっと",
}


def names(path, words):
  """lower case -> (size, written form) of the names not in `words`."""
  best = {}
  with open(path, encoding="utf-8") as f:
    for line in f:
      value, reading, cost = line.rstrip("\n").split("\t")
      lower = value.lower()
      if not 3 <= len(lower) <= 16 or lower in words:
        continue
      spelled = reading == "".join(LETTERS[c] for c in lower)
      size = 55 if spelled else 40 if int(cost) <= 10800 else 50
      # The usual way to write it: the cheapest, then the one with both cases.
      rank = (int(cost), value.isupper() or value.islower(), value)
      if lower not in best or rank < best[lower][0]:
        best[lower] = (rank, size, value)
  return {w: (size, value) for w, (_, size, value) in best.items()}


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
  with open(os.path.join(DATA, "continuation", "english_words.inc"),
            encoding="utf-8") as f:
    for word in re.findall(r'\{"([a-z]+)", \d\}', f.read()):
      words.setdefault(word, 35)
  lines = ["%s %d\n" % (word, size) for word, size in words.items()]
  if len(sys.argv) > 2:
    for word, (size, value) in names(sys.argv[2], words).items():
      shown = "" if value == word else " " + value
      lines.append("%s %d%s\n" % (word, size, shown))
  lines.sort(key=lambda line: line.split(" ")[0])
  out = os.path.join(DATA, "english", "words.txt")
  with open(out, "w", encoding="ascii", newline="\n") as f:
    f.writelines(lines)
  print("%d words, %d bytes" % (len(lines), os.path.getsize(out)))


if __name__ == "__main__":
  main()
