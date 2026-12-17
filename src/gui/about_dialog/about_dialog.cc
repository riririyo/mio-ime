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

#include "gui/about_dialog/about_dialog.h"

#include <QtGui>
#include <algorithm>
#include <memory>
#include <string>

#include "base/file_util.h"
#include "base/process.h"
#include "base/run_level.h"
#include "base/sakiyomi_update.h"
#include "base/sakiyomi_urls.h"
#include "base/system_util.h"
#include "base/version.h"
#include "base/zenz_stats.h"
#include "config/config_handler.h"
#include "protocol/config.pb.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "gui/base/util.h"

namespace mozc {
namespace gui {
namespace {

void defaultLinkActivated(const QString &str) {
  QByteArray utf8 = str.toUtf8();
  Process::OpenBrowser(std::string(utf8.data(), utf8.length()));
}

inline void Replace(QString &str, const char pattern[], const char repl[]) {
  str.replace(QLatin1String(pattern), QLatin1String(repl));
}

inline void Replace(QString &str, const char pattern[], const QString &repl) {
  str.replace(QLatin1String(pattern), repl);
}

QString ReplaceString(const QString &str) {
  QString replaced(str);
  Replace(replaced, "[ProductName]", GuiUtil::ProductName());

#ifdef GOOGLE_JAPANESE_INPUT_BUILD
  Replace(replaced, "[ProductUrl]", "https://www.google.co.jp/ime/");
  Replace(replaced, "[ForumUrl]",
          "https://support.google.com/gboard/community?hl=ja");
  Replace(replaced, "[ForumName]", QObject::tr("product forum"));
#else  // GOOGLE_JAPANESE_INPUT_BUILD
  // sakiyomi's own GitHub page (base/sakiyomi_urls.h is the one place that
  // names the repository).
  Replace(replaced, "[ProductUrl]", sakiyomi_urls::kRepositoryUrl);
  Replace(replaced, "[ForumUrl]", sakiyomi_urls::kIssuesUrl);
  Replace(replaced, "[ForumName]", QString::fromUtf8("問題を知らせる"));
#endif  // GOOGLE_JAPANESE_INPUT_BUILD

  const std::string credit_filepath =
      FileUtil::JoinPath(SystemUtil::GetDocumentDirectory(), "credits_en.html");
  Replace(replaced, "credits_en.html", credit_filepath.c_str());

  return replaced;
}

// sakiyomi: a line that says whether the Zenz correction can run, and if not,
// why, in plain words. It checks the installed files, the settings and whether
// the scorer process is up (it starts on the first conversion, so "waiting" is
// normal). File names and reason counts go to a small "詳しく" line below.
QString ZenzStatusLine() {
#ifdef _WIN32
  const std::shared_ptr<const config::Config> config =
      config::ConfigHandler::GetSharedConfig();
  const std::string dir = SystemUtil::GetServerDirectory();
  const auto exists = [&](const char *name) {
    return FileUtil::FileExists(FileUtil::JoinPath(dir, name)).ok();
  };
  QString state;
  QString details;
  if (!config->use_zenz_live_correction()) {
    state = QString::fromUtf8("停止（設定でオフ）");
  } else if (!config->use_live_conversion()) {
    state = QString::fromUtf8("停止（ライブ変換がオフ）");
  } else if (!exists("mozc_zenz_scorer.exe")) {
    state = QString::fromUtf8("停止（予測の部品が見つかりません）");
    details = QString::fromUtf8("mozc_zenz_scorer.exe がありません");
  } else if (!exists("llama-server.exe")) {
    state = QString::fromUtf8("停止（予測の部品が見つかりません）");
    details = QString::fromUtf8("llama-server.exe がありません");
  } else if (!exists("models\\zenz-v3.2-small-Q5_K_M.gguf")) {
    state = QString::fromUtf8("停止（予測の部品が見つかりません）");
    details = QString::fromUtf8(
        "models\\zenz-v3.2-small-Q5_K_M.gguf がありません");
  } else if (::WaitNamedPipeW(L"\\\\.\\pipe\\mozc_zenz_scorer", 0) ||
             ::GetLastError() == ERROR_SEM_TIMEOUT) {
    state = QString::fromUtf8("動作中");
  } else {
    state = QString::fromUtf8("待機中（最初の変換で起動します）");
  }
  // sakiyomi: the reason-code counts ("直近の結果") were developer detail and
  // did not fit the dialog; only a missing part is named now.
  QString line =
      QString::fromUtf8("<br><small>Zenz（変換の補正）: ") + state +
      QString::fromUtf8("</small>");
  if (!details.isEmpty()) {
    line += QString::fromUtf8(
                "<br><small style=\"color:#5F6673;\">") +
            details.toHtmlEscaped() + QString::fromUtf8("</small>");
  }
  return line;
#else
  return QString();
#endif
}

void SetLabelText(QLabel *label) {
  label->setText(ReplaceString(label->text()));
}
}  // namespace

AboutDialog::AboutDialog(QWidget *parent)
    : QDialog(parent), callback_(nullptr) {
  setupUi(this);
  setWindowFlags(Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint);
  setWindowModality(Qt::NonModal);
  QPalette window_palette;
  window_palette.setColor(QPalette::Window, QColor(255, 255, 255));
  window_palette.setColor(QPalette::WindowText, QColor(0, 0, 0));
  setPalette(window_palette);
  setAutoFillBackground(true);
#ifdef GOOGLE_JAPANESE_INPUT_BUILD
  const std::string version_info = "(" + Version::GetMozcVersion() + ")";
#else  // GOOGLE_JAPANESE_INPUT_BUILD
  const std::string version_info = Version::GetMozkeyReleaseVersion();
#endif  // GOOGLE_JAPANESE_INPUT_BUILD
#ifndef GOOGLE_JAPANESE_INPUT_BUILD
  // sakiyomi: version, build id and where it comes from.
  const QString about_text =
      QString::fromUtf8("sakiyomi ") + QLatin1String(version_info.c_str()) +
      QString::fromUtf8("  (build ") +
      QLatin1String(sakiyomi_update::CurrentBuildId()) +
      QString::fromUtf8(")<br><small>本ソフトは Mozc / Mozkey（BSD-3）"
                        "をもとにしています</small>") +
      ZenzStatusLine();
  version_label->setTextFormat(Qt::RichText);
  version_label->setText(about_text);
#else
  version_label->setText(QLatin1String(version_info.c_str()));
#endif
  GuiUtil::ReplaceWidgetLabels(this);
#ifndef GOOGLE_JAPANESE_INPUT_BUILD
  // The Japanese copyright line wraps to three lines, and the fixed layout of
  // the .ui file left room for two: give the lower part 36 px more.
  {
    constexpr int kExtra = 36;
    setMinimumSize(width(), height() + kExtra);
    setMaximumSize(width(), height() + kExtra);
    resize(width(), height() + kExtra);
    color_frame->resize(color_frame->width(),
                        color_frame->height() + kExtra);
    gridLayoutWidget_2->resize(gridLayoutWidget_2->width(),
                               gridLayoutWidget_2->height() + kExtra);
    pushButton->move(pushButton->x(), pushButton->y() + kExtra);
    label_6->setWordWrap(true);
  }
#endif

  QPalette palette;
  palette.setColor(QPalette::Window, QColor(236, 233, 216));
  color_frame->setPalette(palette);
  color_frame->setAutoFillBackground(true);

  // change font size for product name
  QFont font = label->font();
#ifdef _WIN32
  font.setPointSize(22);
#endif  // _WIN32

#ifdef __APPLE__
  font.setPointSize(26);
#endif  // __APPLE__

  label->setFont(font);

  SetLabelText(label_terms);
  SetLabelText(label_credits);

  product_image_ =
      std::make_unique<QImage>(QLatin1String(":/product_logo.png"));
}

void AboutDialog::paintEvent(QPaintEvent *event) {
  // draw product logo
  QPainter painter(this);
  const QRect image_rect = product_image_->rect();
  // allow clipping on right / bottom borders
  const QRect draw_rect(std::max(5, width() - image_rect.width() - 15),
                        std::max(0, color_frame->y() - image_rect.height()),
                        image_rect.width(), image_rect.height());
  painter.drawImage(draw_rect, *product_image_);
}

void AboutDialog::SetLinkCallback(LinkCallbackInterface *callback) {
  callback_ = callback;
}

void AboutDialog::linkActivated(const QString &link) {
  // we don't activate the link if about dialog is running as root
  if (!RunLevel::IsValidClientRunLevel()) {
    return;
  }
  if (callback_ != nullptr) {
    callback_->linkActivated(link);
  } else {
    defaultLinkActivated(link);
  }
}

}  // namespace gui
}  // namespace mozc
