// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QToolBar>

#include "Core/Core.h"
#include "DolphinQt/Haoke/HaokeWindows.h"

class QAction;
class QComboBox;
class QMenu;
class QPushButton;

class HaokeQuickBar final : public QToolBar
{
  Q_OBJECT

public:
  explicit HaokeQuickBar(QWidget* parent = nullptr);

  void UpdateEmulationState(Core::State state);
  void SyncVisualState();

signals:
  void SaveStatesWallClicked();
  void QuickSaveClicked();
  void QuickLoadClicked();
  void FastForwardToggled(bool enabled);
  void FastForwardSpeedChanged(float speed);
  void ResolutionCycleClicked();
  void WiiPresetSelected(HaokeWin::WiiControlPreset preset, bool reset_kb_mouse);
  void ConfigureControllersClicked();
  void ConfigureHotkeysClicked();
  void WiiShakePressed();
  void WiiShakeReleased();
  void FpsToggleClicked(bool enabled);
  void BackupRestoreClicked();
  void CheatImportClicked();

private:
  QPushButton* MakeBtn(const QString& text, bool checkable = false);
  void RebuildWiiPresetMenu();

  QPushButton* m_btn_wall = nullptr;
  QPushButton* m_btn_qsave = nullptr;
  QPushButton* m_btn_qload = nullptr;
  QPushButton* m_btn_ff = nullptr;
  QComboBox* m_speed_combo = nullptr;
  QPushButton* m_btn_res = nullptr;
  QPushButton* m_btn_wii_preset = nullptr;
  QMenu* m_wii_preset_menu = nullptr;
  QPushButton* m_btn_shake = nullptr;
  QPushButton* m_btn_fps = nullptr;
  QPushButton* m_btn_backup = nullptr;
  QPushButton* m_btn_cheats = nullptr;
  bool m_ff_active = false;
};
