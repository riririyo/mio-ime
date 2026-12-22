#!/usr/bin/env python3
"""Makes src/data/typo/kana_trigram.bin: how likely a kana follows two kana.

The numbers come from the converter's own dictionary: sentences are drawn at
random from its word costs and connection costs (the model that converts), and
their kana are counted. No other text is used.

  python3 -I tools/typo/make_kana_trigram.py     (needs numpy)

File: kSymbols^3 bytes, [a][b][c] = min(255, round(-ln P(c | a, b) * 500 / 32)).
Symbols: 0 = start / end, 1..86 = U+3041..U+3096, 87 = U+30FC (ー).
"""
import glob
import os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "..", "src", "data")
SYMBOLS = 88
CHAINS = 40000
STEPS = 160


def symbols(key):
  out = []
  for c in key:
    if "\u3041" <= c <= "\u3096":
      out.append(ord(c) - 0x3040)
    elif c == "\u30fc":
      out.append(87)
    else:
      return None
  return out


def main():
  rng = np.random.default_rng(1)
  words = []
  oss = os.path.join(DATA, "dictionary_oss")
  for path in sorted(glob.glob(os.path.join(oss, "dictionary0*.txt"))):
    with open(path, encoding="utf-8") as f:
      for line in f:
        key, lid, rid, cost, _ = line.rstrip("\n").split("\t", 4)
        s = symbols(key)
        if s:
          words.append((int(lid), int(rid), np.exp(-int(cost) / 500.0), s))
  words.sort(key=lambda w: w[0])
  lid = np.array([w[0] for w in words])
  rid = np.array([w[1] for w in words])
  weight = np.array([w[2] for w in words])
  with open(os.path.join(oss, "connection_single_column.txt"),
            encoding="utf-8") as f:
    n = int(f.readline())
    trans = np.fromstring(f.read(), dtype=np.int32, sep="\n").reshape(n, n)
  total = np.bincount(lid, weights=weight, minlength=n)
  cumulative = np.cumsum(weight)
  start = np.searchsorted(lid, np.arange(n), side="left")
  end = np.searchsorted(lid, np.arange(n), side="right")
  low = np.where(start > 0, cumulative[np.maximum(start - 1, 0)], 0.0)
  follow = np.exp(-trans / 500.0) * total[None, :]
  follow[:, 0] = np.exp(-trans[:, 0] / 500.0)  # the end of a sentence
  follow = np.cumsum(follow, axis=1)
  counts = np.zeros((SYMBOLS,) * 3)
  state = np.zeros(CHAINS, dtype=np.int64)
  tails = [(0, 0)] * CHAINS
  for _ in range(STEPS):
    draw = rng.random(CHAINS) * follow[state, -1]
    nxt = np.empty(CHAINS, dtype=np.int64)
    for r in np.unique(state):
      at = state == r
      nxt[at] = np.searchsorted(follow[r], draw[at], side="right")
    nxt = np.minimum(nxt, n - 1)
    pick = np.searchsorted(
        cumulative, low[nxt] + rng.random(CHAINS) * total[nxt], side="right")
    pick = np.clip(pick, start[nxt], np.maximum(end[nxt] - 1, start[nxt]))
    for i in range(CHAINS):
      a, b = tails[i]
      if nxt[i] == 0:
        if b:
          counts[a, b, 0] += 1
        tails[i] = (0, 0)
        state[i] = 0
        continue
      for c in words[pick[i]][3]:
        counts[a, b, c] += 1
        a, b = b, c
      tails[i] = (a, b)
      state[i] = rid[pick[i]]
  uni = counts.sum(axis=(0, 1)) + 0.5
  uni /= uni.sum()
  bi = counts.sum(axis=0)
  bi = (bi + 5 * uni[None, :]) / (bi.sum(axis=1, keepdims=True) + 5)
  tri = (counts + 5 * bi[None, :, :]) / (counts.sum(axis=2, keepdims=True) + 5)
  table = np.clip(np.rint(-np.log(tri) * 500 / 32), 0, 255).astype(np.uint8)
  out = os.path.join(DATA, "typo", "kana_trigram.bin")
  os.makedirs(os.path.dirname(out), exist_ok=True)
  table.tofile(out)
  print("%d kana drawn, %d bytes -> %s" % (counts.sum(), table.size, out))


if __name__ == "__main__":
  main()
