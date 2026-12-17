#!/bin/bash
# Conversion accuracy with Zenz on / off (see SAKIYOMI.md, "Zenz health").
# Needs a llama-server with zenz-v3.2-small on 127.0.0.1:$SAKIYOMI_ZENZ_PORT
# (the CI workflow sakiyomi-zenz-eval.yaml starts it). Usage (from src/):
#   evaluation/sakiyomi/run_zenz_eval.sh report.md
set -uo pipefail
cd "$(dirname "$0")/../.."
BIN=${SAKIYOMI_EVAL_BIN:-bazel-bin/evaluation/sakiyomi/sakiyomi_eval}
REPORT=${1:-sakiyomi_zenz_report.md}
PORT=${SAKIYOMI_ZENZ_PORT:?set SAKIYOMI_ZENZ_PORT}
D=evaluation/sakiyomi/data
RAW=$(mktemp)
FAILS=$(mktemp)
# Context check first (a sentence committed for real, then a homophone),
# Zenz off and on; SAKIYOMI_ZENZ_ONLY_CTX=1 stops after it.
CTXR=""
for c in all zenz zenz_notopic; do
  prof=$(mktemp -d)
  "$BIN" --eval_set=$D/eval_set.tsv --pass=ctx --config="$c" \
    --zenz_port="$PORT" --zenz_api_key="${SAKIYOMI_ZENZ_KEY:-}" --zenz_timeout_ms="${SAKIYOMI_ZENZ_TIMEOUT:-180}" \
    --profile="$prof" --out="$RAW.ctx.$c" >/dev/null 2>&1 || true
  rm -rf "$prof"
  CTXR="$CTXR $c=$RAW.ctx.$c"
done
python3 -I evaluation/sakiyomi/make_ctx_report.py $CTXR > "$REPORT.ctx"
cat "$REPORT.ctx"
if [ "${SAKIYOMI_ZENZ_ONLY_CTX:-0}" = 1 ]; then
  cp "$REPORT.ctx" "$REPORT"
  exit 0
fi
SETS="own:$D/conv_set.tsv gibberish:$D/conv_gibberish.tsv colloquial_test:$D/conv_colloquial.tsv colloquial_train:$D/conv_colloquial_train.tsv reported:$D/conv_zenz_reported.tsv names:$D/conv_names.tsv ai:$D/conv_ai.tsv"
if [ -n "${SAKIYOMI_AJIMEE_SET:-}" ] && [ -s "${SAKIYOMI_AJIMEE_SET}" ]; then
  SETS="$SETS ajimee:${SAKIYOMI_AJIMEE_SET}"
fi
# Zenz off ("all"), Zenz on ("zenz"), Zenz on without the topic hint, plain
# Mozkey settings + Zenz ("off_zenz"; the converter tuning stays, see report).
for c in all zenz zenz_notopic off_zenz; do
  for spec in $SETS; do
    name=${spec%%:*}; file=${spec#*:}
    prof=$(mktemp -d)
    "$BIN" --pass=conv --config="$c" --conv_set="$file" --conv_name="$name" \
      --zenz_port="$PORT" --zenz_api_key="${SAKIYOMI_ZENZ_KEY:-}" --zenz_timeout_ms="${SAKIYOMI_ZENZ_TIMEOUT:-180}" \
      --profile="$prof" --out="$RAW" 2>/dev/null >/dev/null
    rm -rf "$prof"
  done
done
# Timeout sweep (configuration zenz): what a longer wait gains.
SWEEP_FILES=""
for tmo in ${SAKIYOMI_ZENZ_SWEEP:-180 300 500 800 1000}; do
  for spec in $SETS; do
    name=${spec%%:*}; file=${spec#*:}
    prof=$(mktemp -d)
    "$BIN" --pass=conv --config=zenz --conv_set="$file" --conv_name="$name" \
      --zenz_port="$PORT" --zenz_api_key="${SAKIYOMI_ZENZ_KEY:-}" --zenz_timeout_ms="$tmo" \
      --profile="$prof" --out="$RAW.t$tmo" 2>/dev/null >/dev/null
    rm -rf "$prof"
  done
  SWEEP_FILES="$SWEEP_FILES $tmo=$RAW.t$tmo"
done
# Left context length (configuration zenz): every case of the own and the
# colloquial set types into one long document, so Zenz gets up to N characters
# of what came before. Zenz request latency (median / p95) and accuracy.
LAT="$RAW.lat"
for left in ${SAKIYOMI_ZENZ_LEFT_SWEEP:-24 48 100}; do
  for spec in own:$D/conv_set.tsv colloquial_test:$D/conv_colloquial.tsv; do
    name=${spec%%:*}; file=${spec#*:}
    prof=$(mktemp -d)
    "$BIN" --pass=conv --config=zenz --conv_set="$file" --conv_name="${name}@left$left" \
      --conv_running_context --zenz_left_context="$left" \
      --zenz_port="$PORT" --zenz_api_key="${SAKIYOMI_ZENZ_KEY:-}" --zenz_timeout_ms="${SAKIYOMI_ZENZ_TIMEOUT:-180}" \
      --profile="$prof" --out="$LAT" 2>/dev/null >/dev/null
    rm -rf "$prof"
  done
done
{
  echo
  echo "### Zenz left context: latency and accuracy (one long document)"
  echo
  echo "| set | left chars | live exact (Zenz) | Space exact | Space CER | Zenz requests | timeouts | median ms | p95 ms |"
  echo "|---|---|---|---|---|---|---|---|---|"
  awk '
    function kv(k,   i, a) { for (i = 1; i <= NF; i++) { split($i, a, "="); if (a[1] == k) return substr($i, length(k) + 2) } return "" }
    / pass=conv / { s = kv("set"); ex[s] = kv("exact"); lx[s] = kv("live_exact"); ce[s] = kv("cer"); order[++n] = s }
    / pass=zenzstat / { s = kv("set"); rq[s] = kv("requests"); to[s] = kv("timeouts"); md[s] = kv("lat_med_ms"); p9[s] = kv("lat_p95_ms") }
    END { for (i = 1; i <= n; i++) { s = order[i]; split(s, b, "@left"); printf "| %s | %s | %s | %s | %s | %s | %s | %s | %s |\n", b[1], b[2], lx[s], ex[s], ce[s], rq[s], to[s], md[s], p9[s] } }
  ' "$LAT"
} > "$REPORT.lat"
python3 -I evaluation/sakiyomi/make_zenz_report.py "$RAW" $SWEEP_FILES > "$REPORT"
cat "$REPORT.lat" >> "$REPORT"
cat "$REPORT.ctx" >> "$REPORT"
cat "$REPORT"
