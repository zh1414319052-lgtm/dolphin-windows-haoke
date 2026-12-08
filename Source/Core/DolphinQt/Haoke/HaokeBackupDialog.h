// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;
class QTextEdit;

class HaokeBackupDialog final : public QDialog
{
  Q_OBJECT

public:
  explicit HaokeBackupDialog(QWidget* parent = nullptr);

  // Exposed for unit testing / programmatic verification (Zip Slip & filter invariants)
  static bool IsSafeRelativeZipEntry(const QString& entry_name, QString& out_clean_rel);

private:
  void OnExportBackup();
  void OnImportBackup();
  void AppendLog(const QString& line);

  QTextEdit* m_log = nullptr;
  QLabel* m_summary = nullptr;
  QPushButton* m_export_btn = nullptr;
  QPushButton* m_import_btn = nullptr;
};
