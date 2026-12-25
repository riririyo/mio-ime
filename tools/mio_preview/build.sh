#!/bin/bash
# usage: build.sh SRC OUTBIN
S=$1; I="-Istub -I$S"; Q="$(pkg-config --cflags Qt6Widgets 2>/dev/null || echo -I/usr/include/x86_64-linux-gnu/qt6 -I/usr/include/x86_64-linux-gnu/qt6/QtWidgets -I/usr/include/x86_64-linux-gnu/qt6/QtGui -I/usr/include/x86_64-linux-gnu/qt6/QtCore)"
O=$2.d; mkdir -p $O
mkdir -p gen; for g in monthly_recap typing_history; do sed "s/out.append(kMaskChar)/out.append(std::string(kMaskChar))/" $S/session/$g.cc > gen/$g.new; cmp -s gen/$g.new gen/$g.cc || cp gen/$g.new gen/$g.cc; done
F="main.cc stub/crypto.cc gen/monthly_recap.cc gen/typing_history.cc stub/recent.cc $S/gui/config_dialog/monthly_recap_dialog.cc $S/gui/config_dialog/typing_history_dialog.cc $S/gui/config_dialog/welcome_dialog.cc $S/gui/config_dialog/full_screen.cc $S/gui/config_dialog/feature_picture.cc $S/gui/config_dialog/notice.cc $S/base/sakiyomi_update.cc"
for x in $S/gui/config_dialog/mio_*.cc $S/gui/base/mio_*.cc; do [ -f $x ] && F="$F $x"; done
[ -f $O/main.o ] && [ -n "$(find $S/gui/config_dialog stub *.h -name "*.h" -newer $O/main.o)" ] && ALL=1
n=0; for f in $F; do o=$O/$(basename $f .cc).o; if [ ! -f $o ] || [ $f -nt $o ] || [ -n "$ALL" ]; then g++ -std=c++20 -fPIC -O0 -w $I $Q -c $f -o $o || rm -f $2 & n=$((n+1)); [ $((n%4)) = 0 ] && wait; fi; done; wait
g++ $O/*.o -o $2 $(pkg-config --libs absl_status absl_statusor absl_strings absl_time absl_flat_hash_map 2>/dev/null) -lQt6Widgets -lQt6Gui -lQt6Core
