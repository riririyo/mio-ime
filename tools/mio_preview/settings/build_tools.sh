#!/bin/bash
# usage: settings/build_tools.sh OUTBIN   (after settings/build.sh OUTBIN2; pass OUTBIN2 as $2)
# The other windows of mozc_tool (dictionary, word registration, key and roman
# tables, ...), linked with the objects of the settings preview.
H=$(cd "$(dirname "$0")/.." && pwd); S=$(realpath $H/../../src); OUT=$(realpath -m "$1"); O=$OUT.d; P=$(realpath "$2").d; G=$P/gen
QT=/usr/lib/qt6/libexec; [ -x $QT/uic ] || QT=$(dirname "$(command -v uic6 || command -v uic)")
mkdir -p $O; cd $S
for u in $(ls gui/*/*.ui); do d=$G/$(dirname $u); mkdir -p $d; h=$d/ui_$(basename $u .ui).h; [ $h -nt $u ] || $QT/uic $u -o $h; done
MOC="gui/config_dialog/keymap_editor gui/config_dialog/roman_table_editor gui/config_dialog/keybinding_editor gui/config_dialog/keybinding_editor_delegate gui/config_dialog/command_sequence_editor_dialog gui/dictionary_tool/dictionary_tool gui/dictionary_tool/dictionary_content_table_widget gui/dictionary_tool/import_dialog gui/word_register_dialog/word_register_dialog gui/administration_dialog/administration_dialog gui/post_install_dialog/post_install_dialog gui/error_message_dialog/error_message_dialog"
L="$H/settings/tools.cc"
for m in $MOC; do o=$O/moc_$(basename $m).cc; [ $o -nt $m.h ] || $QT/moc $m.h -o $o; L="$L $o $m.cc"; done
L="$L gui/dictionary_cost_inspector/dictionary_cost_dialog.cc gui/dictionary_cost_inspector/cost_model.cc gui/config_dialog/roman_table_rules.cc gui/config_dialog/command_sequence_delegate.cc gui/base/external_dictionary_settings_dialog.cc session/keymap.cc composer/key_parser.cc composer/key_event_util.cc"
[ -n "$(find gui -name "*.h" -newer $O/tools.o 2>/dev/null)" ] && ALL=1
# Ubuntu's abseil is older than the one mio is built with.
sed 's/name.starts_with(\("[^"]*"\))/absl::StartsWith(name, \1)/; s/name.ends_with(\("[^"]*"\))/absl::EndsWith(name, \1)/' session/keymap.cc > $O/t.cc; cmp -s $O/t.cc $O/keymap.cc || cp $O/t.cc $O/keymap.cc
sed 's/\*line = Util::StripUtf8Bom(\*line)/*line = std::string(Util::StripUtf8Bom(*line))/; s/ << s;/;/' gui/dictionary_tool/dictionary_tool.cc > $O/t.cc; cmp -s $O/t.cc $O/dictionary_tool.cc || cp $O/t.cc $O/dictionary_tool.cc
L=$(echo " $L" | sed "s# session/keymap.cc# $O/keymap.cc#; s# gui/dictionary_tool/dictionary_tool.cc# $O/dictionary_tool.cc#")
F="-include absl/status/statusor.h -include absl/strings/match.h -DMIO_SRC=\\\"$S\\\" -DMOZC_BUILD -std=c++20 -fPIC -O0 -w -I$H/settings/shim -I$G/shim -I$G -I$S $(pkg-config --cflags Qt6Widgets)"
for f in $L; do [ -f $f ] || continue; o=$O/$(basename $f .cc).o; { [ -z "$ALL" ] && [ $o -nt $f ]; } || echo "$f $o"; done > $O/todo
xargs -r -P4 -L1 bash -c 'g++ '"$F"' -c $0 -o $1 2> $1.log || { echo "FAILED $0"; grep -m4 -E "error" $1.log; }' < $O/todo
g++ $O/*.o $(ls $P/*.o | grep -v "/main.o") -o $OUT -Wl,--warn-unresolved-symbols $(pkg-config --libs protobuf $(pkg-config --list-all | grep -o '^absl_[a-z0-9_]*')) -lQt6Widgets -lQt6Gui -lQt6Core 2>&1 | grep -o "undefined reference to .*" | sort -u | head -60
