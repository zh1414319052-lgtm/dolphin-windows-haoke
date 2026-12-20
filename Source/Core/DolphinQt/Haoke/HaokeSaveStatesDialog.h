// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QString>

#include <array>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

class HaokeSaveStatesDialog final : public QDialog
{
  Q_OBJECT

public:
  struct Callbacks
  {
    std::function<void(int slot)> save_slot;
    std::function<void(int slot)> load_slot;
    std::function<void()> on_settings_changed;
  };

  explicit HaokeSaveStatesDialog(const QString& game_id, const QString& game_title,
                                 bool emulation_running, Callbacks callbacks,
                                 QWidget* parent = nullptr);

  void RefreshSlots();

private:
  struct SlotCardWidgets
  {
    QLabel* thumb_label = nullptr;
    QLabel* title_label = nullptr;
    QLabel* time_label = nullptr;
    QPushButton* save_btn = nullptr;
    QPushButton* load_btn = nullptr;
    QPushButton* delete_btn = nullptr;
  };

  QWidget* BuildSlotCard(int slot, SlotCardWidgets& out);
  QString FormatRelativeTime(const QString& file_path) const;

  QString m_game_id;
  QString m_game_title;
  bool m_running = false;
  Callbacks m_callbacks;

  QCheckBox* m_auto_save_check = nullptr;
  QComboBox* m_quick_slot_combo = nullptr;
  bool ConfirmSlot(int slot, bool save);
  QLabel* m_exit_preview = nullptr;
  QLabel* m_exit_status = nullptr;
  QPushButton* m_exit_load = nullptr;
  QLabel* m_slot10_status = nullptr;
  QPushButton* m_slot10_save = nullptr;
  QPushButton* m_slot10_load = nullptr;
  QPushButton* m_slot10_delete = nullptr;

  std::array<SlotCardWidgets, 6> m_cards{};
};
