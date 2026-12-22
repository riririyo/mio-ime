// The palette Qt gives the fusion style in the Windows light / dark app theme.
#pragma once
#include <QApplication>
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QStyle>
inline void PreviewPalette(QApplication* app, bool dark) {
  app->setFont(QFont("Yu Gothic UI", 9));
  if (!dark) { app->setPalette(app->style()->standardPalette()); return; }
  QPalette p;
  const QColor w(32, 32, 32), b(45, 45, 45), t(255, 255, 255);
  p.setColor(QPalette::Window, w);
  p.setColor(QPalette::Button, QColor(60, 60, 60));
  p.setColor(QPalette::Base, b);
  p.setColor(QPalette::AlternateBase, w);
  for (auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
    p.setColor(r, t);
    p.setColor(QPalette::Disabled, r, QColor(157, 157, 157));
  }
  p.setColor(QPalette::PlaceholderText, QColor(255, 255, 255, 128));
  p.setColor(QPalette::Highlight, QColor(0, 120, 212));
  app->setPalette(p);
}
