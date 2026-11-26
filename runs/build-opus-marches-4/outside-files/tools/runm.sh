#!/bin/bash
# runm.sh out base ms games e1 e2 ...
out=$1; base=$2; ms=$3; g=$4; shift 4
D=/private/tmp/castle-batch/8bab3db7-b541-49e6-885c-3cb23846b7df/build-opus-marches-4
: > $D/tools/$out
for e in "$@"; do echo "$e $(python3 $D/tools/match.py $D/bin/$e $D/bin/$base $g $ms 2>&1 | tail -1)" >> $D/tools/$out; done
echo DONE >> $D/tools/$out
