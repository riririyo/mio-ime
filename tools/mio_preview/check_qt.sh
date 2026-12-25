#!/bin/bash
# usage: check_qt.sh   (from tools/mio_preview, after settings/build.sh)
# mio ships a Qt without some of its parts (-no-feature-... in
# src/build_tools/build_qt.py). The system Qt has them all, so a preview that
# builds says nothing about that: this compiles the windows of mio with those
# parts marked as missing.
H=$(cd "$(dirname "$0")" && pwd); S=$H/../../src; C=$H/gen/qtcfg; G=$(realpath "${1:-$H/settings_preview.d}")/gen
QT=/usr/include/x86_64-linux-gnu/qt6; [ -d $QT ] || QT=$(pkg-config --variable=includedir Qt6Core)
OFF=$(grep -o "'-no-feature-[a-z0-9_-]*'" $S/build_tools/build_qt.py | sed "s/'-no-feature-//; s/'//; s/-/_/g" | paste -sd'|')
for m in Core Gui Widgets; do l=${m,,}; mkdir -p $C/Qt$m; sed -E "s/^(#define QT_FEATURE_($OFF)) 1$/\1 -1/" $QT/Qt$m/qt$l-config.h > $C/Qt$m/qt$l-config.h; done
grep -c " -1$" $C/QtCore/qtcore-config.h
cd $S; bad=0
# -Dsmall=char: a Windows header does the same to every name "small".
for f in $(ls gui/{config_dialog,base,dictionary_tool,word_register_dialog,administration_dialog,error_message_dialog,dictionary_cost_inspector}/*.cc | grep -vE "_(test|main|libmain|win|mac)[._]|_win.cc|win_util|msime|query_client|singleton"); do
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do sleep 0.2; done
  ( clang++ -fsyntax-only -std=c++20 -w -Dsmall=char -ferror-limit=5 -I$C -I$C/QtCore -I$C/QtGui -I$C/QtWidgets -DMIO_SRC='""' -I$H/settings/shim -I$G/shim -I$G -I$S $(pkg-config --cflags Qt6Widgets) $f > $C/$(basename $f).log 2>&1 ; E=$(grep "error:" $C/$(basename $f).log | grep -vE "absl|overloaded '='|binary expression")  # the system's abseil is older
    [ -z "$E" ] && echo "ok   $f" || { echo "FAIL $f"; echo "$E" | head -4; } ) &
done; wait
