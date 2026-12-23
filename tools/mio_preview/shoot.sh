#!/bin/bash
# usage: shoot.sh PREVIEW OUTDIR   every window, light and dark
mkdir -p $2; export QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=${SCALE:-1} XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/tmp}
one() { MIO_PROFILE=$(mktemp -d) $1 $2 $3 $4 2>&1 | grep -v "propagateSizeHints\|raise()\|fontconfig\|QStandardPaths"; }
for m in welcome recap empty off history apps long many toast; do for t in "" dark; do one $1 $2 $m $t & done; wait; done
one $1 $2 image
