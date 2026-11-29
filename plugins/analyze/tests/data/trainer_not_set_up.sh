#!/bin/sh
# A stand-in for tools/train.sh on a machine where `tools/train.sh setup` was
# never run: it prints train.sh's sentence and exits with its "not set up"
# status (78), for test_trainer_setup.cpp.
echo "train.sh: no virtualenv: run 'tools/train.sh setup' first" >&2
exit 78
