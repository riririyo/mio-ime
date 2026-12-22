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
for f in gui/config_dialog/{mio_style,mio_widgets,welcome_dialog,monthly_recap_dialog,typing_history_dialog,paste_learn_dialog,config_dialog}.cc; do
  ( clang++ -fsyntax-only -std=c++20 -w -ferror-limit=5 -I$C -I$C/QtCore -I$C/QtGui -I$C/QtWidgets -DMIO_SRC='""' -I$H/settings/shim -I$G/shim -I$G -I$S $(pkg-config --cflags Qt6Widgets) $f > $C/$(basename $f).log 2>&1 && echo "ok   $f" || { echo "FAIL $f"; grep -m4 "error" $C/$(basename $f).log; } ) &
done; wait
