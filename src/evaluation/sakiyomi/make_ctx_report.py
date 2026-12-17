#!/usr/bin/env python3
"""Markdown tables of the context check (pass ctx, see SAKIYOMI.md).

Usage: make_ctx_report.py RAW [RAW ...]   (each RAW: label=path of --out file)
"""
import sys

RUNS = [
    ("none", "nothing before"),
    ("field", "sentence only in the field"),
    ("same_field", "typed in the same field"),
    ("same_app", "typed in the same app, new field"),
    ("other_app", "typed in another app"),
    ("old", "typed 45 min earlier (same app)"),
    ("same_app_off", "same app, モジレコ off"),
    ("password", "typed in a password field"),
    ("excluded", "typed in an excluded app"),
    ("plain_feed", "typed in 標準変換"),
    ("plain_none", "標準変換 probe, nothing before"),
    ("plain_field", "標準変換 probe, sentence in the field"),
    ("plain_use", "標準変換 probe after typing"),
]
RESULT_RUNS = ["none", "field", "same_field", "same_app", "other_app", "old",
               "same_app_off"]
PRIVACY_RUNS = ["password", "excluded", "plain_feed", "plain_field",
                "plain_use"]


def field(r, i, prefix=""):
  if i >= len(r):
    return ""
  v = r[i]
  if prefix and v.startswith(prefix):
    v = v[len(prefix):]
  return v


def main():
  out = ["### Context check: a sentence first, then a homophone\n",
         "Each case is typed key by key and converted with Space after the "
         "sentence before it was put in front of it in different ways "
         "(columns). ok = the wanted word is the first candidate of the first "
         "segment; for a neutral case (no wanted word) the first candidate "
         "must be the one with nothing before. Privacy runs: same = the first "
         "candidate is the one of its baseline (none, or the 標準変換 probe "
         "with nothing before).\n"]
  for arg in sys.argv[1:]:
    label, path = arg.split("=", 1)
    rows = []
    try:
      for line in open(path, encoding="utf-8"):
        if line.startswith("ctx "):
          rows.append(line[4:].rstrip("\n").split("\t"))
    except OSError:
      pass
    if not rows:
      continue
    cases = []
    by = {}
    for r in rows:
      name, run = r[0], r[1]
      if name not in by:
        by[name] = {}
        cases.append(name)
      by[name][run] = r
    out.append("Configuration: %s\n" % label)
    out.append("| case | " + " | ".join(RESULT_RUNS) + " | " +
               " | ".join(PRIVACY_RUNS) + " |")
    out.append("|---" * (1 + len(RESULT_RUNS) + len(PRIVACY_RUNS)) + "|")
    totals = {run: [0, 0] for run in RESULT_RUNS + PRIVACY_RUNS}
    for name in cases:
      cells = []
      control = False
      for run in RESULT_RUNS + PRIVACY_RUNS:
        r = by[name].get(run)
        if r is None:
          cells.append("")
          continue
        verdict = field(r, 7)
        if "control" in field(r, 10):
          control = True
        first = field(r, 6).split(",")[0]
        cells.append("%s %s" % (verdict, first))
        if verdict in ("ok", "same"):
          totals[run][0] += 1
        if verdict in ("ok", "MISS", "same", "DIFF"):
          totals[run][1] += 1
      want = field(by[name].get("same_field", by[name][next(iter(by[name]))]),
                   12, "want=")
      out.append("| %s%s (want %s) | %s |" % (
          name, " (control)" if control else "", want or "-",
          " | ".join(cells)))
    out.append("| **total** | " + " | ".join(
        "%d/%d" % tuple(totals[r]) for r in RESULT_RUNS + PRIVACY_RUNS) + " |")
    out.append("")
    out.append("<details><summary>Every run (live conversion, after Space, "
               "ranks, first 5, what was committed, topic words)</summary>\n")
    out.append("| case | run | live | after Space | want rank | rival rank "
               "| first 5 | | committed before | topic memory | モジレコ words |")
    out.append("|---|---|---|---|---|---|---|---|---|---|---|")
    labels = dict(RUNS)
    for r in rows:
      out.append("| %s | %s | %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (
          field(r, 0), labels.get(field(r, 1), field(r, 1)), field(r, 2),
          field(r, 3), field(r, 4), field(r, 5),
          field(r, 6).replace(",", ", "), field(r, 7),
          field(r, 8, "before="), field(r, 9, "topics="),
          field(r, 11, "recent=").replace(",", ", ")))
    out.append("\n</details>\n")
  print("\n".join(out))


if __name__ == "__main__":
  main()
