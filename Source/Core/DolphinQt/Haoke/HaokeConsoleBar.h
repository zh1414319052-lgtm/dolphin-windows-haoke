// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QFrame>

class QButtonGroup;
class QLineEdit;
class QPushButton;

class HaokeConsoleBar final : public QFrame
{
  Q_OBJECT

public:
  enum class PlatformFilter : int
  {
    All = 0,
    GameCube = 1,
    Wii = 2,
    WiiWare = 3,
  };

  enum class StatusFilter : int
  {
    All = 0,
    Favorites = 1,
    Recent = 2,
  };

  explicit HaokeConsoleBar(QWidget* parent = nullptr);

  void UpdatePlatformCounts(int total, int gc, int wii, int wiiware);
  void UpdateResumeState();
  void UpdateViewButton(bool is_list_view);
  void UpdateThemeButton();
  void SetPlatformFilter(PlatformFilter filter);
  void FocusSearch();

signals:
  void PlatformFilterChanged(HaokeConsoleBar::PlatformFilter filter);
  void StatusFilterChanged(HaokeConsoleBar::StatusFilter filter);
  void SearchTextChanged(const QString& text);
  void ResumeLastGameClicked();
  void ToggleViewModeClicked();
  void CycleThemeClicked();

private:
  QPushButton* MakePillButton(const QString& text, bool checkable);

  QButtonGroup* m_platform_group = nullptr;
  QPushButton* m_btn_all_platforms = nullptr;
  QPushButton* m_btn_gc = nullptr;
  QPushButton* m_btn_wii = nullptr;
  QPushButton* m_btn_wiiware = nullptr;

  QButtonGroup* m_status_group = nullptr;
  QPushButton* m_btn_status_all = nullptr;
  QPushButton* m_btn_status_fav = nullptr;
  QPushButton* m_btn_status_recent = nullptr;

  QLineEdit* m_search_edit = nullptr;
  QPushButton* m_btn_resume = nullptr;
  QPushButton* m_btn_view = nullptr;
  QPushButton* m_btn_theme = nullptr;
};
