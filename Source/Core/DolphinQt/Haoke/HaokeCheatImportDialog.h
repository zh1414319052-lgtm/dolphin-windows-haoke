// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QString>

#include <string>
#include <vector>

#include "Common/CommonTypes.h"
#include "Core/ActionReplay.h"
#include "Core/GeckoCode.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QTextEdit;

class HaokeCheatImportDialog final : public QDialog
{
  Q_OBJECT

public:
  struct ParsedCheats
  {
    std::vector<Gecko::GeckoCode> gecko_codes;
    std::vector<ActionReplay::ARCode> ar_codes;
  };

  explicit HaokeCheatImportDialog(std::string game_id, u16 game_revision,
                                  const QString& game_title, QWidget* parent = nullptr);

  bool DidImport() const { return m_did_import; }

  // Helper utilities: automatic UTF-8 / GB18030 / GBK decoding & Gecko/AR parser
  static QString DecodeChineseTextBytes(const QByteArray& bytes, QString* out_encoding = nullptr);
  static ParsedCheats ParseCheatText(const QString& text, bool default_as_ar = false);

private:
  void OnLoadFile();
  void OnPasteClipboard();
  void OnPreviewChanged();
  void OnImportClicked();

  std::string m_game_id;
  u16 m_game_revision = 0;
  bool m_did_import = false;

  QTextEdit* m_editor = nullptr;
  QLabel* m_status_label = nullptr;
  QCheckBox* m_enable_imported = nullptr;
  QCheckBox* m_enable_global_cheats = nullptr;
  QPushButton* m_import_btn = nullptr;
};
