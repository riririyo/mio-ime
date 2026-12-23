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

#include "gui/administration_dialog/administration_dialog.h"

#include <QDialogButtonBox>
#include <QString>
#include <QVBoxLayout>

#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"

#ifdef _WIN32
#include "base/run_level.h"
#include "win32/cache_service/cache_service_manager.h"
#endif  // _WIN32

namespace mozc {
namespace gui {

AdministrationDialog::AdministrationDialog() {
  setWindowTitle(QStringLiteral("管理者の設定"));
  setWindowFlags(Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                 Qt::MSWindowsFixedSizeDialogHint | Qt::WindowStaysOnTopHint);
  setWindowModality(Qt::NonModal);

  auto *column = new QVBoxLayout(this);
  column->setContentsMargins(20, 20, 20, 16);
  column->setSpacing(16);
  auto *card = new mio::Card(this);
  card->setMinimumWidth(480);
  column->addWidget(card);
  const auto add = [card](const QString &name) {
    auto *control = new mio::Switch(name, card);
    card->Add(new mio::Row(name, QString(), control, card));
    return control;
  };
  in_memory_ = add(QStringLiteral("変換用の辞書を常にメモリに置く"));
  elevated_ = add(QStringLiteral("管理者として動くアプリでは mio を使わない"));

  auto *buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  column->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::accepted, this,
          &AdministrationDialog::Save);
  connect(buttons, &QDialogButtonBox::rejected, this, &QWidget::close);

#ifdef _WIN32
  elevated_->setChecked(RunLevel::GetElevatedProcessDisabled());
  in_memory_->setChecked(CacheServiceManager::IsEnabled() ||
                         CacheServiceManager::IsRunning());
#endif  // _WIN32
  mio::DressWindow(this, QStringLiteral("保存"));
}

bool AdministrationDialog::CanStartService() {
#ifdef _WIN32
  if (in_memory_->isChecked() && !CacheServiceManager::HasEnoughMemory()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("この PC のメモリでは、辞書を常にメモリに置くことが"
                            "できません。"));
    return false;
  }
#endif  // _WIN32

  return true;
}

void AdministrationDialog::Save() {
#ifdef _WIN32
  if (CanStartService()) {
    const bool result = in_memory_->isChecked()
                            ? CacheServiceManager::EnableAutostart()
                            : CacheServiceManager::DisableService();
    if (!result) {
      mio::Say(this, windowTitle(),
               QStringLiteral("辞書をメモリに置く設定を変えられませんでした。"
                              "管理者の権限が必要です。"));
    }
  }

  if (RunLevel::GetElevatedProcessDisabled() != elevated_->isChecked() &&
      !RunLevel::SetElevatedProcessDisabled(elevated_->isChecked())) {
    mio::Say(this, windowTitle(),
             QStringLiteral("管理者として動くアプリの設定を変えられません"
                            "でした。管理者の権限が必要です。"));
  }
#endif  // _WIN32
  close();
}

}  // namespace gui
}  // namespace mozc
