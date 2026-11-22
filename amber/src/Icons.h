#pragma once
#include <QIcon>
#include <QString>

// Painted SmartIcons (no image files needed).
QIcon smartIcon(const QString& id);
QIcon appIcon();
QIcon classicIcon(const QString& id);   // 24x24 button-bar set for the classic (DeScribe-style) interface
