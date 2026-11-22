#!/bin/sh
# A stand-in for `tools/train.sh tonematch` that obeys the trainer protocol of
# plugins/analyze/src/tonematch_neural/trainer_runner.h, for the command's
# tests: progress lines out, result.json and the model files in <job>/out.
# It trains nothing: the "model" is a network of the repository's own test
# data. Behaviour comes from the environment:
#   FAKE_TRAINER_LINES    file of progress lines to print (required)
#   FAKE_TRAINER_MODEL    the .nam to hand back (required)
#   FAKE_TRAINER_ECO      an eco .nam to hand back (optional)
#   FAKE_TRAINER_WEIGHTS  weights_use of the result (default distributable)
#   FAKE_TRAINER_MODE     ok (default) | crash | cancel | grandchild
#                         cancel: signal our parent (the operator's cancel),
#                         then wait for its SIGTERM and write a cancelled result.
#                         grandchild: like train.sh's python, a subshell holding
#                         our stdout does the "training" (sleep, then a marker
#                         and a result); its pid goes to FAKE_TRAINER_PIDFILE.
#                         The script then signals our parent and waits.
if [ "$1" != tonematch ] || [ "$2" != --job ] || [ ! -f "$3" ]; then
  echo "usage: train.sh tonematch --job FILE" >&2
  exit 2
fi
out="$(dirname "$3")/out"
mkdir -p "$out" || exit 1

finish() {
  cp "$FAKE_TRAINER_MODEL" "$out/model.nam" || exit 1
  eco=""
  if [ -n "${FAKE_TRAINER_ECO:-}" ]; then
    cp "$FAKE_TRAINER_ECO" "$out/eco.nam" || exit 1
    eco='"eco":"eco.nam",'
  fi
  printf '{"schema":"sonora.tonematch.result/1","stop":"%s","model":"model.nam",%s"architecture":"wavenet_feather","base_model_id":"base-a","weights_use":"%s","training":{"pipeline":"training/tonematch","seed":1}}\n' \
    "$1" "$eco" "${FAKE_TRAINER_WEIGHTS:-distributable}" >"$out/result.json"
}

cat "$FAKE_TRAINER_LINES"
case "${FAKE_TRAINER_MODE:-ok}" in
crash)
  exit 3
  ;;
cancel)
  sleep 3600 &
  waiting=$!
  trap 'kill "$waiting" 2>/dev/null; finish cancelled; exit 130' TERM
  kill -TERM "$PPID"
  wait "$waiting"
  ;;
grandchild)
  (sleep 30; touch "$out/grandchild-finished"; finish done) &
  echo "$!" >"$FAKE_TRAINER_PIDFILE"
  kill -TERM "$PPID"
  wait
  ;;
*)
  finish done
  ;;
esac
