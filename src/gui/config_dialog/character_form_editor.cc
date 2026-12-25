// Copyright 2010-2021, Google Inc.
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//     * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//     * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "gui/config_dialog/character_form_editor.h"

#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QString>
#include <algorithm>
#include <string>
#include <vector>

#include "config/config_handler.h"
#include "gui/config_dialog/mio_widgets.h"

namespace mozc {
namespace gui {
namespace {

using Form = config::Config::CharacterForm;

QString GroupName(const std::string &group) {
  if (group == "ア") return QStringLiteral("カタカナ");
  if (group == "0") return QStringLiteral("数字");
  if (group == "A") return QStringLiteral("英字");
  return QString::fromStdString(group);
}

QComboBox *MakeForm(const QString &name, QWidget *parent) {
  auto *box = new mio::Select(parent);
  box->addItem(QStringLiteral("全角"),
               static_cast<int>(config::Config::FULL_WIDTH));
  box->addItem(QStringLiteral("半角"),
               static_cast<int>(config::Config::HALF_WIDTH));
  box->addItem(QStringLiteral("前と同じ"),
               static_cast<int>(config::Config::LAST_FORM));
  box->setAccessibleName(name);
  return box;
}

}  // namespace

CharacterFormEditor::CharacterFormEditor(QWidget *parent) : QWidget(parent) {
  auto *grid = new QGridLayout(this);
  grid->setContentsMargins(0, 0, 0, 4);
  grid->setHorizontalSpacing(12);
  grid->setVerticalSpacing(6);
  grid->setColumnStretch(0, 1);
  int column = 1;
  for (const QString &name :
       {QStringLiteral("変換する前"), QStringLiteral("変換した後")}) {
    auto *label = new QLabel(name, this);
    label->setProperty("role", "sub");
    grid->addWidget(label, 0, column++);
  }
}

void CharacterFormEditor::MakeLines(const config::Config &config) {
  for (const Line &line : lines_) {
    delete line.preedit->parentWidget()->findChild<QLabel *>(
        QString::fromStdString("group " + line.group));
    delete line.preedit;
    delete line.conversion;
  }
  lines_.clear();
  auto *grid = static_cast<QGridLayout *>(layout());
  int row = 1;
  for (const auto &rule : config.character_form_rules()) {
    if (rule.group().empty()) continue;
    const QString name = GroupName(rule.group());
    auto *label = new QLabel(name, this);
    label->setObjectName(QString::fromStdString("group " + rule.group()));
    Line line;
    line.group = rule.group();
    line.preedit = MakeForm(QStringLiteral("%1、変換する前").arg(name), this);
    line.conversion = MakeForm(QStringLiteral("%1、変換した後").arg(name), this);
    // Katakana being typed is always full width.
    line.preedit->setEnabled(rule.group() != "ア");
    grid->addWidget(label, row, 0);
    grid->addWidget(line.preedit, row, 1);
    grid->addWidget(line.conversion, row, 2);
    for (QComboBox *box : {line.preedit, line.conversion}) {
      connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
              [this](int) {
                if (on_change) on_change();
              });
    }
    lines_.push_back(line);
    ++row;
  }
}

void CharacterFormEditor::Load(const config::Config &config) {
  config::Config with_rules = config;
  // There is always something to edit.
  if (config.character_form_rules_size() == 0) {
    config::Config defaults;
    config::ConfigHandler::GetDefaultConfig(&defaults);
    *with_rules.mutable_character_form_rules() =
        defaults.character_form_rules();
  }
  std::vector<std::string> groups;
  for (const auto &rule : with_rules.character_form_rules()) {
    if (!rule.group().empty()) groups.push_back(rule.group());
  }
  if (!std::equal(groups.begin(), groups.end(), lines_.begin(), lines_.end(),
                  [](const std::string &group, const Line &line) {
                    return group == line.group;
                  })) {
    MakeLines(with_rules);
  }
  size_t i = 0;
  for (const auto &rule : with_rules.character_form_rules()) {
    if (rule.group().empty()) continue;
    const Line &line = lines_[i++];
    line.preedit->setCurrentIndex(std::max(
        0, line.preedit->findData(
               static_cast<int>(rule.preedit_character_form()))));
    line.conversion->setCurrentIndex(std::max(
        0, line.conversion->findData(
               static_cast<int>(rule.conversion_character_form()))));
  }
}

void CharacterFormEditor::Save(config::Config *config) const {
  if (lines_.empty()) return;
  config->clear_character_form_rules();
  for (const Line &line : lines_) {
    auto *rule = config->add_character_form_rules();
    rule->set_group(line.group);
    rule->set_preedit_character_form(
        static_cast<Form>(line.preedit->currentData().toInt()));
    rule->set_conversion_character_form(
        static_cast<Form>(line.conversion->currentData().toInt()));
  }
}

}  // namespace gui
}  // namespace mozc
