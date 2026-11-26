#!/bin/sh
# run engine with doubled time: args: move pos ms
exec "$(dirname "$0")/../eng_t1" "$1" "$2" $(( $3 * 4 ))
