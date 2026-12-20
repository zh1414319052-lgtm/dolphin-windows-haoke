// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeWindows.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string_view>

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QImage>
#include <QLocale>
#include <QSettings>
#include <QStyleHints>
#include <QTimer>

#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/Logging/Log.h"
#include "Common/Version.h"

#include "Core/Config/MainSettings.h"
#include "Core/HotkeyManager.h"
#include "Core/HW/Wiimote.h"
#include "Core/HW/WiimoteEmu/Extension/Classic.h"
#include "Core/HW/WiimoteEmu/Extension/Nunchuk.h"
#include "Core/HW/WiimoteEmu/WiimoteEmu.h"

#include "DolphinQt/Settings.h"

#include "InputCommon/ControlReference/ControlReference.h"
#include "InputCommon/ControllerEmu/Control/Control.h"
#include "InputCommon/ControllerEmu/ControlGroup/AnalogStick.h"
#include "InputCommon/ControllerEmu/ControlGroup/Attachments.h"
#include "InputCommon/ControllerEmu/ControlGroup/ControlGroup.h"
#include "InputCommon/ControllerEmu/ControllerEmu.h"
#include "InputCommon/ControllerEmu/Setting/NumericSetting.h"
#include "InputCommon/ControllerEmu/StickGate.h"
#include "InputCommon/ControllerInterface/ControllerInterface.h"
#include "InputCommon/InputConfig.h"

namespace HaokeWin
{
namespace
{
std::atomic<bool> s_is_chinese_ui{false};
std::atomic<bool> s_wii_shake_active{false};
std::atomic<bool> s_wii_shake_override_installed{false};
std::atomic<int> s_wii_shake_generation{0};
QString s_bundled_font_family;

QString SanitizeId(const QString& game_id)
{
  QString out;
  out.reserve(game_id.size());
  for (const QChar c : game_id)
  {
    if (c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-'))
      out.append(c);
  }
  return out;
}

bool MatchesPrimaryChineseTag(const QString& raw_tag)
{
  QString normalized = raw_tag.trimmed().toLower();
  normalized.replace(QLatin1Char('_'), QLatin1Char('-'));
  if (normalized.isEmpty())
    return false;
  const QString primary = normalized.section(QLatin1Char('-'), 0, 0);
  return primary == QStringLiteral("zh");
}
}  // namespace

bool ResolveIsChinesePrimaryLanguage(const QStringList& ui_languages)
{
  if (ui_languages.isEmpty())
    return false;
  // Strictly evaluate ONLY the first item in the system UI language preference list.
  // Never scan subsequent fallback candidates (e.g. [en-US, zh-CN] MUST resolve to English).
  return MatchesPrimaryChineseTag(ui_languages.first());
}

bool IsChineseUI()
{
  return s_is_chinese_ui.load(std::memory_order_relaxed);
}

void SetResolvedChineseUI(bool is_chinese)
{
  s_is_chinese_ui.store(is_chinese, std::memory_order_relaxed);
}

QString Tr(const char* zh_utf8, const char* en_utf8)
{
  return QString::fromUtf8(IsChineseUI() ? zh_utf8 : en_utf8);
}

QString GetAppDisplayName()
{
  return Tr("海豚模拟器", "Dolphin Emulator");
}

QString GetMainWindowTitle()
{
  return QStringLiteral("%1 %2")
      .arg(GetAppDisplayName(), QString::fromUtf8(HAOKE_VERSION_STR));
}

DiscIO::Language GetPreferredGameTitleLanguage()
{
  return IsChineseUI() ? DiscIO::Language::SimplifiedChinese : DiscIO::Language::English;
}

void InstallBundledFont()
{
  // Commercial-use compliant font: Noto Sans SC (SIL OFL 1.1)
  const QString font_path =
      QString::fromStdString(File::GetSysDirectory()) + QString::fromUtf8(BUNDLED_FONT_REL_PATH);
  if (!QFileInfo::exists(font_path))
  {
    WARN_LOG_FMT(COMMON, "HaokeWin: bundled font not found at '{}'", font_path.toStdString());
    return;
  }

  const int font_id = QFontDatabase::addApplicationFont(font_path);
  if (font_id < 0)
  {
    WARN_LOG_FMT(COMMON, "HaokeWin: failed to load bundled font '{}'", font_path.toStdString());
    return;
  }

  const QStringList families = QFontDatabase::applicationFontFamilies(font_id);
  if (!families.isEmpty())
  {
    s_bundled_font_family = families.first();
    QFont app_font(s_bundled_font_family, 10);
    app_font.setStyleStrategy(QFont::PreferAntialias);
    QApplication::setFont(app_font);
  }
}

ThemeMode GetThemeMode()
{
  const int v = Settings::GetQSettings()
                    .value(QStringLiteral("haoke/theme_mode"), static_cast<int>(ThemeMode::FollowSystem))
                    .toInt();
  if (v == static_cast<int>(ThemeMode::LightCeramic))
    return ThemeMode::LightCeramic;
  if (v == static_cast<int>(ThemeMode::DarkTitanium))
    return ThemeMode::DarkTitanium;
  return ThemeMode::FollowSystem;
}

void SetThemeMode(ThemeMode mode)
{
  Settings::GetQSettings().setValue(QStringLiteral("haoke/theme_mode"), static_cast<int>(mode));
  Settings::GetQSettings().sync();
}

ThemeMode CycleThemeMode()
{
  const ThemeMode cur = GetThemeMode();
  ThemeMode next = ThemeMode::LightCeramic;
  if (cur == ThemeMode::FollowSystem)
    next = ThemeMode::LightCeramic;
  else if (cur == ThemeMode::LightCeramic)
    next = ThemeMode::DarkTitanium;
  else
    next = ThemeMode::FollowSystem;
  SetThemeMode(next);
  return next;
}

bool IsEffectiveDarkTheme()
{
  const ThemeMode mode = GetThemeMode();
  if (mode == ThemeMode::DarkTitanium)
    return true;
  if (mode == ThemeMode::LightCeramic)
    return false;
  return Settings::Instance().IsSystemDark();
}

QPalette BuildSchemeCPalette(bool dark)
{
  QPalette p;
  if (!dark)
  {
    // Scheme C Light Ceramic (matching Android Haoke Edition tokens)
    const QColor bg(QStringLiteral("#EAEEF3"));
    const QColor card(QStringLiteral("#F3F6FA"));
    const QColor bright(QStringLiteral("#FAFCFF"));
    const QColor ink(QStringLiteral("#1E2230"));
    const QColor muted(QStringLiteral("#60687C"));
    const QColor accent(QStringLiteral("#5A4FCF"));
    const QColor border(QStringLiteral("#C8D0DC"));

    p.setColor(QPalette::All, QPalette::Window, bg);
    p.setColor(QPalette::All, QPalette::WindowText, ink);
    p.setColor(QPalette::All, QPalette::Base, bright);
    p.setColor(QPalette::All, QPalette::AlternateBase, card);
    p.setColor(QPalette::All, QPalette::ToolTipBase, bright);
    p.setColor(QPalette::All, QPalette::ToolTipText, ink);
    p.setColor(QPalette::All, QPalette::PlaceholderText, muted);
    p.setColor(QPalette::All, QPalette::Text, ink);
    p.setColor(QPalette::All, QPalette::Button, card);
    p.setColor(QPalette::All, QPalette::ButtonText, ink);
    p.setColor(QPalette::All, QPalette::BrightText, Qt::white);
    p.setColor(QPalette::All, QPalette::Light, Qt::white);
    p.setColor(QPalette::All, QPalette::Midlight, QColor(QStringLiteral("#E4E9F0")));
    p.setColor(QPalette::All, QPalette::Mid, border);
    p.setColor(QPalette::All, QPalette::Dark, QColor(QStringLiteral("#A8B2C2")));
    p.setColor(QPalette::All, QPalette::Shadow, QColor(QStringLiteral("#8E99AC")));
    p.setColor(QPalette::All, QPalette::Highlight, accent);
    p.setColor(QPalette::All, QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::All, QPalette::Link, accent);
    p.setColor(QPalette::All, QPalette::LinkVisited, QColor(QStringLiteral("#4338B2")));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::All, QPalette::Accent, accent);
#endif
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#9CA5B8")));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#9CA5B8")));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QStringLiteral("#9CA5B8")));
  }
  else
  {
    // Scheme C Dark Titanium (matching Android Haoke Edition dark tokens)
    const QColor bg(QStringLiteral("#161922"));
    const QColor card(QStringLiteral("#1F2430"));
    const QColor bright(QStringLiteral("#262C3B"));
    const QColor ink(QStringLiteral("#EDF1F8"));
    const QColor muted(QStringLiteral("#9AA5BC"));
    const QColor accent(QStringLiteral("#7B72FF"));
    const QColor border(QStringLiteral("#323A4E"));

    p.setColor(QPalette::All, QPalette::Window, bg);
    p.setColor(QPalette::All, QPalette::WindowText, ink);
    p.setColor(QPalette::All, QPalette::Base, card);
    p.setColor(QPalette::All, QPalette::AlternateBase, bright);
    p.setColor(QPalette::All, QPalette::ToolTipBase, bright);
    p.setColor(QPalette::All, QPalette::ToolTipText, ink);
    p.setColor(QPalette::All, QPalette::PlaceholderText, muted);
    p.setColor(QPalette::All, QPalette::Text, ink);
    p.setColor(QPalette::All, QPalette::Button, bright);
    p.setColor(QPalette::All, QPalette::ButtonText, ink);
    p.setColor(QPalette::All, QPalette::BrightText, Qt::white);
    p.setColor(QPalette::All, QPalette::Light, QColor(QStringLiteral("#3C465E")));
    p.setColor(QPalette::All, QPalette::Midlight, bright);
    p.setColor(QPalette::All, QPalette::Mid, border);
    p.setColor(QPalette::All, QPalette::Dark, QColor(QStringLiteral("#11141C")));
    p.setColor(QPalette::All, QPalette::Shadow, QColor(QStringLiteral("#0B0D12")));
    p.setColor(QPalette::All, QPalette::Highlight, accent);
    p.setColor(QPalette::All, QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::All, QPalette::Link, QColor(QStringLiteral("#38D4F5")));
    p.setColor(QPalette::All, QPalette::LinkVisited, QColor(QStringLiteral("#9F98FF")));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::All, QPalette::Accent, accent);
#endif
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(QStringLiteral("#626C82")));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(QStringLiteral("#626C82")));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(QStringLiteral("#626C82")));
  }
  return p;
}

QString BuildSchemeCStyleSheet(bool dark)
{
  const QString font_rule = s_bundled_font_family.isEmpty()
                                ? QString()
                                : QStringLiteral("font-family: \"%1\";").arg(s_bundled_font_family);
  if (!dark)
  {
    return QStringLiteral(R"(
QWidget {
  %FONT%
}
QMainWindow, QDialog {
  background-color: #EAEEF3;
  color: #1E2230;
}
QMenuBar {
  background-color: #E4E9F0;
  color: #1E2230;
  border-bottom: 1px solid #C8D0DC;
  padding: 2px 6px;
}
QMenuBar::item {
  padding: 5px 10px;
  border-radius: 6px;
}
QMenuBar::item:selected {
  background-color: #DDE0FA;
  color: #4338B2;
}
QMenu {
  background-color: #FAFCFF;
  color: #1E2230;
  border: 1px solid #C8D0DC;
  border-radius: 10px;
  padding: 6px;
}
QMenu::item {
  padding: 6px 24px 6px 14px;
  border-radius: 6px;
}
QMenu::item:selected {
  background-color: #5A4FCF;
  color: #FFFFFF;
}
QToolBar {
  background-color: #F3F6FA;
  border: none;
  border-bottom: 1px solid #C8D0DC;
  spacing: 4px;
  padding: 4px 8px;
}
QToolButton {
  background-color: transparent;
  color: #1E2230;
  border: 1px solid transparent;
  border-radius: 10px;
  padding: 4px 8px;
  font-weight: 500;
}
QToolButton:hover {
  background-color: #FAFCFF;
  border: 1px solid #C8D0DC;
}
QToolButton:pressed, QToolButton:checked {
  background-color: #DDE0FA;
  border: 1px solid #5A4FCF;
  color: #4338B2;
}
QToolButton:disabled {
  color: #9CA5B8;
}
QPushButton {
  background-color: #FAFCFF;
  color: #1E2230;
  border: 1px solid #C8D0DC;
  border-bottom: 2px solid #A8B2C2;
  border-radius: 10px;
  padding: 6px 14px;
  font-weight: 600;
}
QPushButton:hover {
  background-color: #FFFFFF;
  border-color: #5A4FCF;
}
QPushButton:pressed {
  background-color: #DDE0FA;
  border-bottom-width: 1px;
}
QPushButton:disabled {
  background-color: #E4E9F0;
  color: #9CA5B8;
  border-color: #D6DCE6;
}
QPushButton[haokeRole="primary"] {
  background-color: #5A4FCF;
  color: #FFFFFF;
  border: 1px solid #4338B2;
  border-bottom: 2px solid #322894;
}
QPushButton[haokeRole="primary"]:hover {
  background-color: #675CD9;
}
QPushButton[haokeRole="primary"]:pressed {
  background-color: #4338B2;
}
QPushButton[haokeRole="accent"], QPushButton[haokeRole="pill"]:checked {
  background-color: #5A4FCF;
  color: #FFFFFF;
  border: 1px solid #4338B2;
}
QPushButton[haokeRole="cyanActive"] {
  background-color: #26C6EA;
  color: #0B1924;
  border: 1px solid #129FBE;
  border-bottom: 2px solid #0C7C96;
}
QPushButton[haokeRole="danger"] {
  background-color: #F6E1E1;
  color: #B42D2D;
  border: 1px solid #E5B3B3;
}
QPushButton[haokeRole="danger"]:hover {
  background-color: #C83E3E;
  color: #FFFFFF;
}
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
  background-color: #FAFCFF;
  color: #1E2230;
  border: 1px solid #C8D0DC;
  border-radius: 9px;
  padding: 5px 10px;
}
QLineEdit:focus, QComboBox:focus {
  border: 1.5px solid #5A4FCF;
}
QTableView, QListView, QTreeView {
  background-color: #F3F6FA;
  alternate-background-color: #FAFCFF;
  color: #1E2230;
  border: none;
  selection-background-color: #DDE0FA;
  selection-color: #1E2230;
}
QListView::item {
  border-radius: 12px;
  padding: 6px;
}
QListView::item:hover {
  background-color: #E6EAF6;
}
QListView::item:selected {
  background-color: #DDE0FA;
  border: 1.5px solid #5A4FCF;
  color: #1E2230;
}
QHeaderView::section {
  background-color: #E4E9F0;
  color: #4B5368;
  border: none;
  border-bottom: 1px solid #C8D0DC;
  border-right: 1px solid #D6DCE6;
  padding: 6px 8px;
  font-weight: 600;
}
QFrame#haokeConsoleBar {
  background-color: #E4E9F0;
  border-bottom: 1px solid #C8D0DC;
}
QToolBar#haoke_quick_toolbar {
  spacing: 4px;
  padding: 3px 8px;
}
QToolBar#haoke_quick_toolbar QPushButton {
  padding: 2px 9px;
  border-radius: 8px;
  font-size: 12px;
}
QToolBar#haoke_quick_toolbar QPushButton::menu-indicator {
  subcontrol-origin: padding;
  subcontrol-position: right center;
  right: 4px;
  width: 8px;
}
QToolBar#haoke_quick_toolbar QComboBox {
  padding: 2px 8px;
  border-radius: 8px;
  font-size: 12px;
}
QFrame#haokeConsoleBar QPushButton {
  padding: 2px 10px;
  border-radius: 8px;
  font-size: 12px;
}
QFrame#haokeConsoleBar QLineEdit {
  padding: 2px 9px;
  border-radius: 8px;
  font-size: 12px;
}
QFrame[haokeCard="true"] {
  background-color: #FAFCFF;
  border: 1px solid #C8D0DC;
  border-bottom: 2px solid #B5C0D0;
  border-radius: 14px;
}
QTabWidget::pane {
  border: 1px solid #C8D0DC;
  border-radius: 10px;
  background-color: #F3F6FA;
}
QTabBar::tab {
  background-color: #E4E9F0;
  color: #60687C;
  border: 1px solid #C8D0DC;
  border-bottom: none;
  border-top-left-radius: 8px;
  border-top-right-radius: 8px;
  padding: 6px 14px;
  margin-right: 2px;
}
QTabBar::tab:selected {
  background-color: #FAFCFF;
  color: #5A4FCF;
  font-weight: 600;
}
QStatusBar {
  background-color: #E4E9F0;
  color: #60687C;
  border-top: 1px solid #C8D0DC;
}
QScrollBar:vertical {
  background: transparent;
  width: 10px;
  margin: 2px;
}
QScrollBar::handle:vertical {
  background: #BAC4D4;
  border-radius: 5px;
  min-height: 28px;
}
QScrollBar::handle:vertical:hover {
  background: #5A4FCF;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
  height: 0px;
}
)")
        .replace(QStringLiteral("%FONT%"), font_rule);
  }
  else
  {
    return QStringLiteral(R"(
QWidget {
  %FONT%
}
QMainWindow, QDialog {
  background-color: #161922;
  color: #EDF1F8;
}
QMenuBar {
  background-color: #1A1E29;
  color: #EDF1F8;
  border-bottom: 1px solid #2C3448;
  padding: 2px 6px;
}
QMenuBar::item {
  padding: 5px 10px;
  border-radius: 6px;
}
QMenuBar::item:selected {
  background-color: #2D3152;
  color: #A7A0FF;
}
QMenu {
  background-color: #1F2430;
  color: #EDF1F8;
  border: 1px solid #323A4E;
  border-radius: 10px;
  padding: 6px;
}
QMenu::item {
  padding: 6px 24px 6px 14px;
  border-radius: 6px;
}
QMenu::item:selected {
  background-color: #7B72FF;
  color: #FFFFFF;
}
QToolBar {
  background-color: #1B202C;
  border: none;
  border-bottom: 1px solid #2C3448;
  spacing: 4px;
  padding: 4px 8px;
}
QToolButton {
  background-color: transparent;
  color: #EDF1F8;
  border: 1px solid transparent;
  border-radius: 10px;
  padding: 4px 8px;
  font-weight: 500;
}
QToolButton:hover {
  background-color: #262C3B;
  border: 1px solid #3B455E;
}
QToolButton:pressed, QToolButton:checked {
  background-color: #2E2B5C;
  border: 1px solid #7B72FF;
  color: #FFFFFF;
}
QToolButton:disabled {
  color: #5E677D;
}
QPushButton {
  background-color: #262C3B;
  color: #EDF1F8;
  border: 1px solid #3A4359;
  border-bottom: 2px solid #11141C;
  border-radius: 10px;
  padding: 6px 14px;
  font-weight: 600;
}
QPushButton:hover {
  background-color: #2E3649;
  border-color: #7B72FF;
}
QPushButton:pressed {
  background-color: #24214A;
  border-bottom-width: 1px;
}
QPushButton:disabled {
  background-color: #1B202C;
  color: #5E677D;
  border-color: #262C3B;
}
QPushButton[haokeRole="primary"] {
  background-color: #6B61F2;
  color: #FFFFFF;
  border: 1px solid #8880FF;
  border-bottom: 2px solid #453CA8;
}
QPushButton[haokeRole="primary"]:hover {
  background-color: #7B72FF;
}
QPushButton[haokeRole="accent"], QPushButton[haokeRole="pill"]:checked {
  background-color: #6B61F2;
  color: #FFFFFF;
  border: 1px solid #8880FF;
}
QPushButton[haokeRole="cyanActive"] {
  background-color: #38D4F5;
  color: #09151E;
  border: 1px solid #6CE4FC;
  border-bottom: 2px solid #169AB6;
}
QPushButton[haokeRole="danger"] {
  background-color: #3A1F24;
  color: #FF8A8A;
  border: 1px solid #6B2D35;
}
QPushButton[haokeRole="danger"]:hover {
  background-color: #C83E3E;
  color: #FFFFFF;
}
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
  background-color: #141821;
  color: #EDF1F8;
  border: 1px solid #323A4E;
  border-radius: 9px;
  padding: 5px 10px;
}
QLineEdit:focus, QComboBox:focus {
  border: 1.5px solid #38D4F5;
}
QTableView, QListView, QTreeView {
  background-color: #161922;
  alternate-background-color: #1C202B;
  color: #EDF1F8;
  border: none;
  selection-background-color: #2E2B5C;
  selection-color: #FFFFFF;
}
QListView::item {
  border-radius: 12px;
  padding: 6px;
}
QListView::item:hover {
  background-color: #242A3A;
}
QListView::item:selected {
  background-color: #2E2B5C;
  border: 1.5px solid #7B72FF;
  color: #FFFFFF;
}
QHeaderView::section {
  background-color: #1B202C;
  color: #9AA5BC;
  border: none;
  border-bottom: 1px solid #2C3448;
  border-right: 1px solid #262C3B;
  padding: 6px 8px;
  font-weight: 600;
}
QFrame#haokeConsoleBar {
  background-color: #1B202C;
  border-bottom: 1px solid #2C3448;
}
QToolBar#haoke_quick_toolbar {
  spacing: 4px;
  padding: 3px 8px;
}
QToolBar#haoke_quick_toolbar QPushButton {
  padding: 2px 9px;
  border-radius: 8px;
  font-size: 12px;
}
QToolBar#haoke_quick_toolbar QPushButton::menu-indicator {
  subcontrol-origin: padding;
  subcontrol-position: right center;
  right: 4px;
  width: 8px;
}
QToolBar#haoke_quick_toolbar QComboBox {
  padding: 2px 8px;
  border-radius: 8px;
  font-size: 12px;
}
QFrame#haokeConsoleBar QPushButton {
  padding: 2px 10px;
  border-radius: 8px;
  font-size: 12px;
}
QFrame#haokeConsoleBar QLineEdit {
  padding: 2px 9px;
  border-radius: 8px;
  font-size: 12px;
}
QFrame[haokeCard="true"] {
  background-color: #1F2430;
  border: 1px solid #323A4E;
  border-bottom: 2px solid #10131A;
  border-radius: 14px;
}
QTabWidget::pane {
  border: 1px solid #323A4E;
  border-radius: 10px;
  background-color: #1B202C;
}
QTabBar::tab {
  background-color: #1A1E29;
  color: #9AA5BC;
  border: 1px solid #323A4E;
  border-bottom: none;
  border-top-left-radius: 8px;
  border-top-right-radius: 8px;
  padding: 6px 14px;
  margin-right: 2px;
}
QTabBar::tab:selected {
  background-color: #262C3B;
  color: #38D4F5;
  font-weight: 600;
}
QStatusBar {
  background-color: #1A1E29;
  color: #9AA5BC;
  border-top: 1px solid #2C3448;
}
QScrollBar:vertical {
  background: transparent;
  width: 10px;
  margin: 2px;
}
QScrollBar::handle:vertical {
  background: #3A4359;
  border-radius: 5px;
  min-height: 28px;
}
QScrollBar::handle:vertical:hover {
  background: #7B72FF;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
  height: 0px;
}
)")
        .replace(QStringLiteral("%FONT%"), font_rule);
  }
}

bool IsFavorite(const QString& game_id)
{
  const QString id = SanitizeId(game_id);
  if (id.isEmpty())
    return false;
  const QStringList favs = Settings::GetQSettings().value(QStringLiteral("haoke/favorites")).toStringList();
  return favs.contains(id);
}

void SetFavorite(const QString& game_id, bool favorite)
{
  const QString id = SanitizeId(game_id);
  if (id.isEmpty())
    return;
  QSettings& s = Settings::GetQSettings();
  QStringList favs = s.value(QStringLiteral("haoke/favorites")).toStringList();
  if (favorite)
  {
    if (!favs.contains(id))
      favs.append(id);
  }
  else
  {
    favs.removeAll(id);
  }
  s.setValue(QStringLiteral("haoke/favorites"), favs);
  s.sync();
}

bool ToggleFavorite(const QString& game_id)
{
  const bool next = !IsFavorite(game_id);
  SetFavorite(game_id, next);
  return next;
}

void RecordRecentGame(const QString& game_id, const QString& file_path, const QString& display_title)
{
  const QString id = SanitizeId(game_id);
  QSettings& s = Settings::GetQSettings();
  if (!id.isEmpty())
  {
    QStringList recent = s.value(QStringLiteral("haoke/recent_ids")).toStringList();
    recent.removeAll(id);
    recent.prepend(id);
    while (recent.size() > 30)
      recent.removeLast();
    s.setValue(QStringLiteral("haoke/recent_ids"), recent);
    s.setValue(QStringLiteral("haoke/last_game_id"), id);
  }
  if (!file_path.isEmpty())
    s.setValue(QStringLiteral("haoke/last_game_path"), file_path);
  if (!display_title.isEmpty())
    s.setValue(QStringLiteral("haoke/last_game_title"), display_title);
  s.sync();
}

QStringList GetRecentGameIds()
{
  return Settings::GetQSettings().value(QStringLiteral("haoke/recent_ids")).toStringList();
}

QString GetLastPlayedGameId()
{
  return Settings::GetQSettings().value(QStringLiteral("haoke/last_game_id")).toString();
}

QString GetLastPlayedGamePath()
{
  return Settings::GetQSettings().value(QStringLiteral("haoke/last_game_path")).toString();
}

QString GetLastPlayedGameTitle()
{
  return Settings::GetQSettings().value(QStringLiteral("haoke/last_game_title")).toString();
}

QString GetCustomCoversDir()
{
  const QString dir = QString::fromStdString(File::GetUserPath(D_USER_IDX)) + QStringLiteral("HaokeCovers");
  QDir().mkpath(dir);
  return dir;
}

QString GetCustomCoverPath(const QString& game_id)
{
  const QString id = SanitizeId(game_id);
  if (id.isEmpty())
    return {};
  return GetCustomCoversDir() + QLatin1Char('/') + id + QStringLiteral(".png");
}

bool HasCustomCover(const QString& game_id)
{
  const QString path = GetCustomCoverPath(game_id);
  return !path.isEmpty() && QFileInfo(path).isFile() && QFileInfo(path).size() > 0;
}

bool SaveCustomCover(const QString& game_id, const QString& source_image_path)
{
  const QString dst = GetCustomCoverPath(game_id);
  if (dst.isEmpty())
    return false;
  QImage img(source_image_path);
  if (img.isNull())
    return false;
  // Normalize to standard DVD/GameCube box-art aspect (320x448 max) for crisp GridView rendering.
  QImage scaled = img.scaled(QSize(320, 448), Qt::KeepAspectRatio, Qt::SmoothTransformation);
  return scaled.save(dst, "PNG");
}

bool RemoveCustomCover(const QString& game_id)
{
  const QString dst = GetCustomCoverPath(game_id);
  if (dst.isEmpty() || !QFileInfo::exists(dst))
    return false;
  return QFile::remove(dst);
}

QString GetSaveStateThumbsDir()
{
  const QString dir =
      QString::fromStdString(File::GetUserPath(D_STATESAVES_IDX)) + QStringLiteral("HaokeThumbs");
  QDir().mkpath(dir);
  return dir;
}

QString GetSaveStateThumbPath(const QString& game_id, int slot)
{
  const QString id = SanitizeId(game_id);
  if (id.isEmpty() || slot < EXIT_SLOT || slot > 10)
    return {};
  if (slot == EXIT_SLOT)
    return GetSaveStateThumbsDir() + QStringLiteral("/%1.auto.png").arg(id);
  return GetSaveStateThumbsDir() + QStringLiteral("/%1.s%2.png").arg(id).arg(slot, 2, 10, QLatin1Char('0'));
}

QString GetSaveStateSlotPath(const QString& game_id, int slot)
{
  const QString id = SanitizeId(game_id);
  if (id.isEmpty() || slot < EXIT_SLOT || slot > 10)
    return {};
  if (slot == EXIT_SLOT)
    return QString::fromStdString(File::GetUserPath(D_STATESAVES_IDX)) +
           QStringLiteral("%1.haoke_auto.sav").arg(id);
  return QString::fromStdString(File::GetUserPath(D_STATESAVES_IDX)) +
         QStringLiteral("%1.s%2").arg(id).arg(slot, 2, 10, QLatin1Char('0'));
}

bool HasSaveStateSlot(const QString& game_id, int slot)
{
  const QString path = GetSaveStateSlotPath(game_id, slot);
  return !path.isEmpty() && QFileInfo(path).isFile() && QFileInfo(path).size() > 0;
}

int GetResumeSlot(const QString& game_id)
{
  // Preserve the old quick-slot fallback. Never infer that a legacy slot 10
  // was created by an automatic save.
  if (HasSaveStateSlot(game_id, EXIT_SLOT))
    return EXIT_SLOT;
  const int quick = GetQuickStateSlot();
  return HasSaveStateSlot(game_id, quick) ? quick : -1;
}

bool IsAutoSaveOnExitEnabled()
{
  return Settings::GetQSettings().value(QStringLiteral("haoke/auto_save_on_exit"), true).toBool();
}

void SetAutoSaveOnExitEnabled(bool enabled)
{
  Settings::GetQSettings().setValue(QStringLiteral("haoke/auto_save_on_exit"), enabled);
  Settings::GetQSettings().sync();
}

int GetQuickStateSlot()
{
  const int slot = Settings::GetQSettings().value(QStringLiteral("haoke/quick_state_slot"), 10).toInt();
  return std::clamp(slot, 1, 10);
}

void SetQuickStateSlot(int slot)
{
  Settings::GetQSettings().setValue(QStringLiteral("haoke/quick_state_slot"), std::clamp(slot, 1, 10));
  Settings::GetQSettings().sync();
}

float NormalizeFastForwardSpeed(float speed)
{
  if (speed <= 0.05f)
    return 0.0f;  // MAX / unlimited
  if (speed < 1.75f)
    return 1.5f;
  if (speed < 2.5f)
    return 2.0f;
  return 3.0f;
}

float GetFastForwardSpeed()
{
  const float raw =
      Settings::GetQSettings().value(QStringLiteral("haoke/fast_forward_speed"), 2.0f).toFloat();
  return NormalizeFastForwardSpeed(raw);
}

void SetFastForwardSpeed(float speed)
{
  Settings::GetQSettings().setValue(QStringLiteral("haoke/fast_forward_speed"),
                                    NormalizeFastForwardSpeed(speed));
  Settings::GetQSettings().sync();
}

QString FormatSpeedShort(float speed)
{
  const float norm = NormalizeFastForwardSpeed(speed);
  if (norm <= 0.0f)
    return QStringLiteral("MAX");
  if (std::fabs(norm - 1.5f) < 0.05f)
    return QStringLiteral("1.5x");
  if (std::fabs(norm - 3.0f) < 0.05f)
    return QStringLiteral("3x");
  return QStringLiteral("2x");
}

void EnsureWiiShakeOverrideInstalled(bool force_reinstall)
{
  if (!force_reinstall && s_wii_shake_override_installed.load(std::memory_order_acquire))
    return;

  InputConfig* const wii_config = Wiimote::GetConfig();
  if (!wii_config || wii_config->GetControllerCount() <= 0)
    return;

  auto override_fn = [](std::string_view group_name, std::string_view control_name,
                        ControlState) -> std::optional<ControlState> {
    if (!s_wii_shake_active.load(std::memory_order_relaxed))
      return std::nullopt;
    if (group_name == WiimoteEmu::Wiimote::SHAKE_GROUP ||
        group_name == WiimoteEmu::Nunchuk::SHAKE_GROUP)
    {
      if (control_name == "X" || control_name == "Y" || control_name == "Z")
        return 1.0;
    }
    return std::nullopt;
  };

  // Attach to emulated Wiimote 1 (index 0) and its Nunchuk attachment if present.
  if (auto* const controller = wii_config->GetController(0))
  {
    const auto lock = controller->GetStateLock();
    controller->SetInputOverrideFunction(override_fn);
    auto* const wiimote = static_cast<WiimoteEmu::Wiimote*>(controller);
    if (auto* const attach_group = static_cast<ControllerEmu::Attachments*>(
            wiimote->GetWiimoteGroup(WiimoteEmu::WiimoteGroup::Attachments)))
    {
      auto& attachments = attach_group->GetAttachmentList();
      if (attachments.size() > WiimoteEmu::ExtensionNumber::NUNCHUK &&
          attachments[WiimoteEmu::ExtensionNumber::NUNCHUK])
      {
        attachments[WiimoteEmu::ExtensionNumber::NUNCHUK]->SetInputOverrideFunction(override_fn);
      }
    }
    s_wii_shake_override_installed.store(true, std::memory_order_release);
  }
}

void SetWiiShakeActive(bool active)
{
  if (active && !s_wii_shake_override_installed.load(std::memory_order_acquire))
    EnsureWiiShakeOverrideInstalled(false);
  s_wii_shake_active.store(active, std::memory_order_relaxed);
  s_wii_shake_generation.fetch_add(1, std::memory_order_relaxed);
}

void TriggerWiiShakePulse(int min_duration_ms)
{
  if (!s_wii_shake_override_installed.load(std::memory_order_acquire))
    EnsureWiiShakeOverrideInstalled(false);
  s_wii_shake_active.store(true, std::memory_order_relaxed);
  const int gen = s_wii_shake_generation.fetch_add(1, std::memory_order_relaxed) + 1;
  QTimer::singleShot(std::max(120, min_duration_ms), qApp, [gen] {
    if (s_wii_shake_generation.load(std::memory_order_relaxed) == gen)
      s_wii_shake_active.store(false, std::memory_order_relaxed);
  });
}

bool IsWiiShakeActive()
{
  return s_wii_shake_active.load(std::memory_order_relaxed);
}

QString GetWiiShakeHotkeyShortLabel()
{
  InputConfig* const hk_config = HotkeyManagerEmu::GetConfig();
  if (!hk_config || hk_config->GetControllerCount() <= 0 || !hk_config->GetController(0))
    return {};
  auto* const wii_group = HotkeyManagerEmu::GetHotkeyGroup(HKGP_WII);
  if (!wii_group)
    return {};
  const auto idx = static_cast<std::size_t>(HK_HAOKE_WII_SHAKE - HK_TRIGGER_SYNC_BUTTON);
  if (idx >= wii_group->controls.size() || !wii_group->controls[idx] ||
      !wii_group->controls[idx]->control_ref)
  {
    return {};
  }

  QString expr =
      QString::fromStdString(wii_group->controls[idx]->control_ref->GetExpression()).trimmed();
  expr.remove(QLatin1Char('`'));
  if (expr.startsWith(QStringLiteral("@(")) && expr.endsWith(QLatin1Char(')')))
    expr = expr.mid(2, expr.size() - 3);
  if (expr.size() > 14)
    expr = expr.left(13) + QStringLiteral("…");
  return expr;
}

namespace
{
ControllerEmu::NumericSetting<bool>* FindBoolSetting(ControllerEmu::ControlGroup* group,
                                                     std::string_view ini_name)
{
  if (!group)
    return nullptr;
  for (auto& setting : group->numeric_settings)
  {
    if (setting && setting->GetType() == ControllerEmu::SettingType::Bool &&
        std::string_view(setting->GetININame()) == ini_name)
    {
      return static_cast<ControllerEmu::NumericSetting<bool>*>(setting.get());
    }
  }
  return nullptr;
}

bool HasAnyMappedControl(const ControllerEmu::ControlGroup* group)
{
  if (!group)
    return false;
  for (const auto& ctrl : group->controls)
  {
    if (ctrl && ctrl->control_ref && !ctrl->control_ref->GetExpression().empty())
      return true;
  }
  return false;
}

void PopulateClassicKeyboardDefaults(WiimoteEmu::Wiimote* wiimote, bool force_overwrite)
{
  if (!wiimote)
    return;
  auto* const buttons = wiimote->GetClassicGroup(WiimoteEmu::ClassicGroup::Buttons);
  auto* const triggers = wiimote->GetClassicGroup(WiimoteEmu::ClassicGroup::Triggers);
  auto* const dpad = wiimote->GetClassicGroup(WiimoteEmu::ClassicGroup::DPad);
  auto* const lstick = static_cast<ControllerEmu::OctagonAnalogStick*>(
      wiimote->GetClassicGroup(WiimoteEmu::ClassicGroup::LeftStick));
  auto* const rstick = static_cast<ControllerEmu::OctagonAnalogStick*>(
      wiimote->GetClassicGroup(WiimoteEmu::ClassicGroup::RightStick));

  if (!force_overwrite &&
      (HasAnyMappedControl(buttons) || HasAnyMappedControl(lstick) || HasAnyMappedControl(dpad)))
  {
    return;
  }

  if (buttons && buttons->controls.size() >= 9)
  {
    // A, B, X, Y, ZL, ZR, -, +, HOME
    buttons->SetControlExpression(0, "SPACE");
    buttons->SetControlExpression(1, "LSHIFT");
    buttons->SetControlExpression(2, "Z");
    buttons->SetControlExpression(3, "X");
    buttons->SetControlExpression(4, "1");
    buttons->SetControlExpression(5, "2");
    buttons->SetControlExpression(6, "MINUS");
    buttons->SetControlExpression(7, "EQUALS");
    buttons->SetControlExpression(8, "RETURN");
  }
  if (triggers && triggers->controls.size() >= 4)
  {
    triggers->SetControlExpression(0, "Q");
    triggers->SetControlExpression(1, "E");
    triggers->SetControlExpression(2, "Q");
    triggers->SetControlExpression(3, "E");
  }
  if (dpad && dpad->controls.size() >= 4)
  {
    dpad->SetControlExpression(0, "UP");
    dpad->SetControlExpression(1, "DOWN");
    dpad->SetControlExpression(2, "LEFT");
    dpad->SetControlExpression(3, "RIGHT");
  }
  if (lstick && lstick->controls.size() >= 4)
  {
    lstick->SetControlExpression(0, "W");
    lstick->SetControlExpression(1, "S");
    lstick->SetControlExpression(2, "A");
    lstick->SetControlExpression(3, "D");
    lstick->SetCalibrationFromGate(ControllerEmu::SquareStickGate(1.0));
  }
  if (rstick && rstick->controls.size() >= 4)
  {
    rstick->SetControlExpression(0, "I");
    rstick->SetControlExpression(1, "K");
    rstick->SetControlExpression(2, "J");
    rstick->SetControlExpression(3, "L");
    rstick->SetCalibrationFromGate(ControllerEmu::SquareStickGate(1.0));
  }
}
}  // namespace

WiiControlPreset GetCurrentWiiPreset()
{
  InputConfig* const wii_config = Wiimote::GetConfig();
  if (!wii_config || wii_config->GetControllerCount() <= 0)
    return WiiControlPreset::Nunchuk;

  auto* const controller = wii_config->GetController(0);
  if (!controller)
    return WiiControlPreset::Nunchuk;

  const auto lock = controller->GetStateLock();
  auto* const wiimote = static_cast<WiimoteEmu::Wiimote*>(controller);
  auto* const attach_group = static_cast<ControllerEmu::Attachments*>(
      wiimote->GetWiimoteGroup(WiimoteEmu::WiimoteGroup::Attachments));
  const u32 selected_ext = attach_group ? attach_group->GetSelectedAttachment() : 0;

  if (selected_ext == WiimoteEmu::ExtensionNumber::NUNCHUK)
    return WiiControlPreset::Nunchuk;
  if (selected_ext == WiimoteEmu::ExtensionNumber::CLASSIC)
    return WiiControlPreset::Classic;

  auto* const options_group = wiimote->GetWiimoteGroup(WiimoteEmu::WiimoteGroup::Options);
  if (auto* const sideways = FindBoolSetting(options_group, WiimoteEmu::Wiimote::SIDEWAYS_OPTION))
  {
    if (sideways->GetValue())
      return WiiControlPreset::Sideways;
  }
  return WiiControlPreset::Upright;
}

QString GetWiiPresetShortLabel(WiiControlPreset preset)
{
  switch (preset)
  {
  case WiiControlPreset::Sideways:
    return Tr("横握", "Sideways");
  case WiiControlPreset::Upright:
    return Tr("直握", "Upright");
  case WiiControlPreset::Nunchuk:
    return Tr("双节棍", "Nunchuk");
  case WiiControlPreset::Classic:
    return Tr("经典手柄", "Classic");
  }
  return Tr("双节棍", "Nunchuk");
}

QString GetWiiPresetDescription(WiiControlPreset preset)
{
  switch (preset)
  {
  case WiiControlPreset::Sideways:
    return Tr("横握遥控器（新超马 Wii / 横版动作）",
              "Sideways Wii Remote (New Super Mario Bros. / 2D)");
  case WiiControlPreset::Upright:
    return Tr("直握遥控器（指针体感 / Wii Sports）",
              "Upright Wii Remote (IR Pointer / Wii Sports)");
  case WiiControlPreset::Nunchuk:
    return Tr("双节棍组合（马力欧银河 / 塞尔达）",
              "Wiimote + Nunchuk (Mario Galaxy / Zelda)");
  case WiiControlPreset::Classic:
    return Tr("经典手柄（异度神剑 / 格斗 / RPG）",
              "Classic Controller (Xenoblade / RPG / Fighting)");
  }
  return {};
}

bool ApplyWiiPreset(WiiControlPreset preset, bool reset_kb_mouse_defaults)
{
  InputConfig* const wii_config = Wiimote::GetConfig();
  if (!wii_config || wii_config->GetControllerCount() <= 0)
    return false;

  auto* const controller = wii_config->GetController(0);
  if (!controller)
    return false;

  {
    const auto lock = controller->GetStateLock();
    auto* const wiimote = static_cast<WiimoteEmu::Wiimote*>(controller);

    if (reset_kb_mouse_defaults)
      wiimote->LoadDefaults(g_controller_interface);

    if (auto* const attach_group = static_cast<ControllerEmu::Attachments*>(
            wiimote->GetWiimoteGroup(WiimoteEmu::WiimoteGroup::Attachments)))
    {
      u32 ext = WiimoteEmu::ExtensionNumber::NONE;
      if (preset == WiiControlPreset::Nunchuk)
        ext = WiimoteEmu::ExtensionNumber::NUNCHUK;
      else if (preset == WiiControlPreset::Classic)
        ext = WiimoteEmu::ExtensionNumber::CLASSIC;
      attach_group->SetSelectedAttachment(ext);
    }

    auto* const options_group = wiimote->GetWiimoteGroup(WiimoteEmu::WiimoteGroup::Options);
    if (auto* const sideways = FindBoolSetting(options_group, WiimoteEmu::Wiimote::SIDEWAYS_OPTION))
      sideways->SetValue(preset == WiiControlPreset::Sideways);
    if (auto* const upright = FindBoolSetting(options_group, WiimoteEmu::Wiimote::UPRIGHT_OPTION))
      upright->SetValue(false);

    if (preset == WiiControlPreset::Classic || reset_kb_mouse_defaults)
      PopulateClassicKeyboardDefaults(wiimote, reset_kb_mouse_defaults);

    wiimote->UpdateReferences(g_controller_interface);
  }

  wii_config->SaveConfig();
  Wiimote::LoadConfig();
  EnsureWiiShakeOverrideInstalled(true);
  return GetCurrentWiiPreset() == preset;
}

}  // namespace HaokeWin
