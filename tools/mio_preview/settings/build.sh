#!/bin/bash
# usage: settings/build.sh OUTBIN   (from tools/mio_preview; needs protobuf-compiler libprotobuf-dev qt6-tools too)
# The real settings window: real sources, real settings format; only the
# converter connection is a stand-in. Functions that are never reached here
# are left unresolved on purpose.
set -e
H=$(cd "$(dirname "$0")/.." && pwd); S=$H/../../src; OUT=$(realpath -m "$1"); O=$OUT.d; G=$O/gen
QT=/usr/lib/qt6/libexec; [ -x $QT/uic ] || QT=$(dirname "$(command -v uic6 || command -v uic)")
mkdir -p $O $G/gui/config_dialog $G/shim/base; cd $S
[ -f $G/protocol/config.pb.h ] && [ ! protocol/config.proto -nt $G/protocol/config.pb.h ] || protoc -I. --cpp_out=$G protocol/*.proto
for u in config_dialog generic_table_editor keybinding_editor; do [ $G/gui/config_dialog/ui_$u.h -nt gui/config_dialog/$u.ui ] || $QT/uic gui/config_dialog/$u.ui -o $G/gui/config_dialog/ui_$u.h; done
for m in config_dialog character_form_editor generic_table_editor combobox_delegate; do [ $G/moc_$m.cc -nt gui/config_dialog/$m.h ] || $QT/moc gui/config_dialog/$m.h -o $G/moc_$m.cc; done
# Ubuntu's abseil is older than the one mio is built with.
sed -E 's/MutexLock (\w+)\((\w+)\)/MutexLock \1(\&\2)/; s/\.lock\(\)/.Lock()/; s/\.unlock\(\)/.Unlock()/' base/thread.h > $G/t.h; cmp -s $G/t.h $G/shim/base/thread.h || cp $G/t.h $G/shim/base/thread.h
for x in base/system_util config/config_handler; do sed -E 's/((Writer|Reader)?MutexLock \w+)\((\w+)\)/\1(\&\3)/' $x.cc > $G/t.cc; y=$G/$(basename $x).cc; cmp -s $G/t.cc $y || cp $G/t.cc $y; done
# The settings as they are on Windows as far as possible: the parts that the
# Windows and Mac versions share, without what only the Linux version has.
sed -E '/^void ConfigDialog::InitializeWindowsImeIconStyleControls/,/^}/s/#ifndef _WIN32/#if 0/; s/!defined\(_WIN32\) && !(defined\(__APPLE__\)|\(defined\(__APPLE__\) && TARGET_OS_OSX\))/0/; s/defined\(_WIN32\) \|\| (defined\(__APPLE__\)|\(defined\(__APPLE__\) && TARGET_OS_OSX\))/1/' gui/config_dialog/config_dialog.cc > $G/t.cc; cmp -s $G/t.cc $G/config_dialog.cc || cp $G/t.cc $G/config_dialog.cc
F="-DMIO_SRC=\\\"$S\\\" -std=c++20 -fPIC -O0 -w -I$H/settings/shim -I$G/shim -I$G -I$S $(pkg-config --cflags Qt6Widgets)"
L="$H/settings/main.cc $H/settings/stand_ins.cc $H/gen/typing_history.cc $H/stub/crypto.cc $H/stub/recent.cc $G/moc_*.cc $G/protocol/config.pb.cc $G/protocol/commands.pb.cc $G/protocol/candidate_window.pb.cc $G/protocol/renderer_style.pb.cc $G/protocol/engine_builder.pb.cc $G/protocol/user_dictionary_storage.pb.cc
 $G/config_dialog.cc gui/config_dialog/character_form_editor.cc gui/config_dialog/generic_table_editor.cc gui/config_dialog/combobox_delegate.cc gui/config_dialog/monthly_recap_dialog.cc gui/config_dialog/typing_history_dialog.cc gui/config_dialog/welcome_dialog.cc gui/config_dialog/paste_learn_dialog.cc prediction/personal_text_import.cc prediction/topic_memory.cc $(ls gui/config_dialog/mio_*.cc)
 gui/base/util.cc gui/base/table_util.cc base/hash.cc $G/system_util.cc base/environ.cc base/file_stream.cc base/clock.cc base/small_lm_model.cc base/run_level.cc
  config/external_dictionary_config.cc
 renderer/renderer_color_theme.cc renderer/renderer_style_config.cc renderer/conversion_status_indicator.cc
 session/monthly_recap.cc composer/english_input_exceptions.cc"
[ -f $O/main.o ] && [ -n "$(find gui/config_dialog $H/preview_palette.h -name "*.h" -newer $O/main.o)" ] && CHANGED=1
for f in $L; do [ -f $f ] || continue; o=$O/$(basename $f .cc).o; if [ ! -f $o ] || [ $f -nt $o ] || [ -n "$ALL" ] || { [ -n "$CHANGED" ] && [[ $f =~ config_dialog|main.cc|moc_ ]]; }; then echo "$f $o"; fi; done > $O/todo
xargs -P4 -L1 bash -c 'E=; [[ $0 = */config_dialog.cc ]] && E="-U__linux__ -include features.h"; g++ '"$F"' $E -c $0 -o $1 2> $1.log || { echo "FAILED $0"; grep -m3 -E "error" $1.log; }' < $O/todo
g++ $O/*.o -o $OUT -Wl,--warn-unresolved-symbols $(pkg-config --libs protobuf $(pkg-config --list-all | grep -o '^absl_[a-z0-9_]*')) -lQt6Widgets -lQt6Gui -lQt6Core 2>&1 | grep -o "undefined reference to .*" | sort -u | grep -v "Zenz\|KeyMap" | head -40
