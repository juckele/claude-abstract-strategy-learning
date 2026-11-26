#!/bin/bash
# bld.sh name [defines...]
n=$1; shift
cc -std=c17 -O2 "$@" -o /private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4/bin/$n /private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4/work/engine.c
