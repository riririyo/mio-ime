#!/bin/bash
mkdir -p $2; export QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=${SCALE:-1}
for m in welcome recap history toast empty; do $1 $2 $m 2>&1 | grep -v "propagateSizeHints\|fontconfig" ; done
for m in welcome recap history toast; do $1 $2 $m dark 2>&1 | grep -v propagateSizeHints; done; ls $2 | tr '\n' ' '
