#!/usr/bin/env python3
"""Markdown table of the context check (pass ctx, see SAKIYOMI.md).

Usage: make_ctx_report.py RAW [RAW ...]   (each RAW: label=path of --out file)
"""
import sys

RUNS = {"none": "nothing before", "field": "sentence only in the field",
        "typed": "sentence typed and committed"}


def main():
  out = ["### Context check: a sentence first, then a homophone\n",
         "Each case is converted three times: with nothing before, with the "
         "sentence only in the text field (preceding text, empty topic "
         "memory), and after the sentence was typed and committed. Rank = "
         "place of the wanted word / the rival among the candidates of the "
         "first segment after Space (- = not in the list).\n"]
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
    out.append("Configuration: %s\n" % label)
    out.append("| case | run | live (before Space) | after Space | wanted rank "
               "| rival rank | first 5 | | committed before | topic words |")
    out.append("|---|---|---|---|---|---|---|---|---|---|")
    for r in rows:
      r = r + [""] * (10 - len(r))
      name, run, live, conv, want, rival, top, ok, before, topics = r[:10]
      before = before.replace("before=", "")
      topics = topics.replace("topics=", "")
      ctl = " (control)" if len(r) > 10 and "control" in r[10] else ""
      out.append("| %s%s | %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (
          name, ctl, RUNS.get(run, run), live, conv, want, rival,
          top.replace(",", ", "), ok, before, topics))
    out.append("")
  print("\n".join(out))


if __name__ == "__main__":
  main()
