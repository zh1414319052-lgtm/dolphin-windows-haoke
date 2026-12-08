// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeBackupDialog.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>

#include <array>
#include <cstdint>
#include <vector>

#include <mz.h>
#include <mz_strm.h>
#include <mz_zip.h>
#include <mz_zip_rw.h>

#include "Common/FileUtil.h"
#include "Common/ScopeGuard.h"
#include "Core/Core.h"
#include "Core/System.h"

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/QtUtils/DolphinFileDialog.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"

namespace
{
// Only user-value directories are backed up; caches, shaders, dumps & logs are always skipped.
// Directory layout matches Android HaokeBackupHelper for cross-device PC <-> Android compatibility.
constexpr std::array<const char*, 6> kBackupTopDirs = {
    "Config", "GC", "Wii/title", "StateSaves", "GameSettings", "HaokeCovers",
};

constexpr qint64 kMaxSingleExtractedBytes = 128LL * 1024 * 1024;  // 128 MB per entry
constexpr qint64 kMaxTotalExtractedBytes = 512LL * 1024 * 1024;   // 512 MB total safety cap
}  // namespace

bool HaokeBackupDialog::IsSafeRelativeZipEntry(const QString& entry_name, QString& out_clean_rel)
{
  QString norm = entry_name;
  norm.replace(QLatin1Char('\\'), QLatin1Char('/'));
  while (norm.startsWith(QStringLiteral("./")))
    norm = norm.mid(2);

  if (norm.isEmpty() || norm.startsWith(QLatin1Char('/')) || norm.contains(QLatin1Char(':')))
    return false;

  const QStringList parts = norm.split(QLatin1Char('/'), Qt::KeepEmptyParts);
  QStringList clean_parts;
  for (const QString& part : parts)
  {
    if (part.isEmpty() || part == QStringLiteral("."))
      continue;
    if (part == QStringLiteral(".."))
      return false;
    clean_parts.append(part);
  }
  if (clean_parts.isEmpty())
    return false;

  // Enforce allowlist of top-level directories so a foreign archive cannot drop stray executables.
  const QString joined = clean_parts.join(QLatin1Char('/'));
  bool allowed = false;
  for (const char* prefix_c : kBackupTopDirs)
  {
    const QString prefix = QString::fromLatin1(prefix_c);
    if (joined == prefix || joined.startsWith(prefix + QLatin1Char('/')))
    {
      allowed = true;
      break;
    }
  }
  if (!allowed)
    return false;

  out_clean_rel = joined;
  return true;
}

HaokeBackupDialog::HaokeBackupDialog(QWidget* parent) : QDialog(parent)
{
  setWindowTitle(
      HaokeWin::Tr("精简存档与配置备份 / 恢复 (ZIP)", "Compact Saves & Config Backup / Restore (ZIP)"));
  setMinimumSize(620, 440);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(18, 16, 18, 16);
  root->setSpacing(12);

  auto* info_card = new QFrame(this);
  info_card->setProperty("haokeCard", true);
  auto* info_layout = new QVBoxLayout(info_card);
  info_layout->setContentsMargins(16, 14, 16, 14);
  info_layout->setSpacing(6);

  auto* title = new QLabel(
      HaokeWin::Tr("📦 一键精简迁移（PC ↔ 安卓浩科版存档互通）",
                   "📦 Compact Migration (PC ↔ Android Haoke Compatible)"),
      info_card);
  title->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));

  m_summary = new QLabel(
      HaokeWin::Tr(
          "仅备份核心用户数据：Config（配置）、GC / Wii/title（记忆卡与主机存档）、"
          "StateSaves（即时存档与缩略图）、GameSettings（金手指与单游戏配置）、HaokeCovers（自定义封面）。\n"
          "自动跳过体积庞大的 Cache / Shaders / Dump / Logs 缓存，恢复时执行严格 Zip Slip 路径安全校验。",
          "Backs up only Config, GC / Wii/title saves, StateSaves (with thumbnails), GameSettings "
          "(cheats & per-game INI), and HaokeCovers. Automatically skips bulky Cache / Shaders / "
          "Dump / Logs and validates every entry against Zip Slip path traversal before restore."),
      info_card);
  m_summary->setWordWrap(true);

  const QString user_dir = QDir::toNativeSeparators(QString::fromStdString(File::GetUserPath(D_USER_IDX)));
  auto* path_lbl = new QLabel(
      HaokeWin::Tr("当前独立数据目录：%1", "Active isolated user directory: %1").arg(user_dir),
      info_card);
  path_lbl->setStyleSheet(QStringLiteral("font-size: 12px; color: #60687C;"));
  path_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);

  info_layout->addWidget(title);
  info_layout->addWidget(m_summary);
  info_layout->addWidget(path_lbl);
  root->addWidget(info_card);

  auto* btn_row = new QHBoxLayout;
  btn_row->setSpacing(10);
  m_export_btn = new QPushButton(HaokeWin::Tr("⬆ 导出精简备份 (ZIP)...", "⬆ Export Backup (ZIP)..."), this);
  m_export_btn->setProperty("haokeRole", QStringLiteral("primary"));
  m_export_btn->setMinimumHeight(38);
  connect(m_export_btn, &QPushButton::clicked, this, &HaokeBackupDialog::OnExportBackup);

  m_import_btn = new QPushButton(HaokeWin::Tr("⬇ 安全合并恢复 (ZIP)...", "⬇ Merge-Restore (ZIP)..."), this);
  m_import_btn->setMinimumHeight(38);
  connect(m_import_btn, &QPushButton::clicked, this, &HaokeBackupDialog::OnImportBackup);

  btn_row->addWidget(m_export_btn, 1);
  btn_row->addWidget(m_import_btn, 1);
  root->addLayout(btn_row);

  m_log = new QTextEdit(this);
  m_log->setReadOnly(true);
  m_log->setPlaceholderText(HaokeWin::Tr("操作记录将显示在此处...", "Backup & restore log appears here..."));
  root->addWidget(m_log, 1);

  auto* footer = new QHBoxLayout;
  footer->addStretch(1);
  auto* close_btn = new QPushButton(HaokeWin::Tr("关闭", "Close"), this);
  connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);
  footer->addWidget(close_btn);
  root->addLayout(footer);
}

void HaokeBackupDialog::AppendLog(const QString& line)
{
  m_log->append(line);
}

void HaokeBackupDialog::OnExportBackup()
{
  const QString default_name = QStringLiteral("Dolphin_Haoke_Backup_%1.zip")
                                   .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmm")));
  const QString zip_path = DolphinFileDialog::getSaveFileName(
      this, HaokeWin::Tr("保存精简备份 ZIP", "Save Compact Backup ZIP"), default_name,
      QStringLiteral("ZIP (*.zip)"));
  if (zip_path.isEmpty())
    return;

  const QString user_root = QDir::cleanPath(QString::fromStdString(File::GetUserPath(D_USER_IDX)));
  QDir root_dir(user_root);

  struct FileEntry
  {
    QString abs_path;
    QString rel_zip_path;
    qint64 size = 0;
  };
  std::vector<FileEntry> files;
  qint64 total_bytes = 0;

  for (const char* rel_dir_c : kBackupTopDirs)
  {
    const QString rel_dir = QString::fromLatin1(rel_dir_c);
    const QString abs_dir = root_dir.filePath(rel_dir);
    if (!QFileInfo::exists(abs_dir))
      continue;

    QDirIterator it(abs_dir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
      const QString file_abs = it.next();
      const QFileInfo fi(file_abs);
      const QString rel = QDir::cleanPath(root_dir.relativeFilePath(file_abs)).replace(QLatin1Char('\\'), QLatin1Char('/'));
      files.push_back({file_abs, rel, fi.size()});
      total_bytes += fi.size();
    }
  }

  if (files.empty())
  {
    ModalMessageBox::information(
        this, HaokeWin::Tr("无可备份内容", "Nothing to Back Up"),
        HaokeWin::Tr("当前数据目录内尚无配置、存档或自定义封面文件。",
                     "No config, saves, or custom covers exist in the current user directory yet."));
    return;
  }

  void* writer = mz_zip_writer_create();
  if (!writer)
    return;
  Common::ScopeGuard writer_guard([&] { mz_zip_writer_delete(&writer); });
  mz_zip_writer_set_compress_method(writer, MZ_COMPRESS_METHOD_DEFLATE);
  mz_zip_writer_set_compress_level(writer, MZ_COMPRESS_LEVEL_DEFAULT);

  const std::string zip_utf8 = zip_path.toStdString();
  if (mz_zip_writer_open_file(writer, zip_utf8.c_str(), 0, 0) != MZ_OK)
  {
    ModalMessageBox::critical(this, HaokeWin::Tr("导出失败", "Export Failed"),
                              HaokeWin::Tr("无法创建目标 ZIP 文件：%1", "Cannot create ZIP file: %1").arg(zip_path));
    return;
  }
  Common::ScopeGuard close_guard([&] { mz_zip_writer_close(writer); });

  int ok_count = 0;
  for (const auto& entry : files)
  {
    const std::string src_utf8 = entry.abs_path.toStdString();
    const std::string name_utf8 = entry.rel_zip_path.toStdString();
    if (mz_zip_writer_add_file(writer, src_utf8.c_str(), name_utf8.c_str()) == MZ_OK)
      ++ok_count;
  }

  AppendLog(HaokeWin::Tr("✓ 导出完成：%1 个文件（原始约 %2 KB）→ %3",
                         "✓ Exported %1 files (~%2 KB raw) -> %3")
                .arg(ok_count)
                .arg((total_bytes + 1023) / 1024)
                .arg(QDir::toNativeSeparators(zip_path)));
  ModalMessageBox::information(
      this, HaokeWin::Tr("备份完成", "Backup Complete"),
      HaokeWin::Tr("已成功导出 %1 个存档与配置文件至：\n%2", "Exported %1 files to:\n%2")
          .arg(ok_count)
          .arg(QDir::toNativeSeparators(zip_path)));
}

void HaokeBackupDialog::OnImportBackup()
{
  if (!Core::IsUninitialized(Core::System::GetInstance()))
  {
    ModalMessageBox::warning(
        this, HaokeWin::Tr("请先停止当前游戏", "Stop Emulation First"),
        HaokeWin::Tr("请先停止正在运行的游戏，再执行存档与配置恢复。",
                     "Please stop the running game before restoring saves and settings."));
    return;
  }

  const QString zip_path = DolphinFileDialog::getOpenFileName(
      this, HaokeWin::Tr("选择精简备份 ZIP", "Select Compact Backup ZIP"), QString(),
      QStringLiteral("ZIP (*.zip)"));
  if (zip_path.isEmpty())
    return;

  void* reader = mz_zip_reader_create();
  if (!reader)
    return;
  Common::ScopeGuard reader_guard([&] { mz_zip_reader_delete(&reader); });

  const std::string zip_utf8 = zip_path.toStdString();
  if (mz_zip_reader_open_file(reader, zip_utf8.c_str()) != MZ_OK)
  {
    ModalMessageBox::critical(this, HaokeWin::Tr("无法打开备份", "Cannot Open Backup"),
                              HaokeWin::Tr("该文件不是有效的 ZIP 压缩包。", "Selected file is not a valid ZIP archive."));
    return;
  }
  Common::ScopeGuard close_guard([&] { mz_zip_reader_close(reader); });

  // Pass 1: validate every single entry (Zip Slip & size safety) before touching disk.
  int valid_entries = 0;
  int skipped_entries = 0;
  qint64 total_uncompressed = 0;
  if (mz_zip_reader_goto_first_entry(reader) == MZ_OK)
  {
    do
    {
      mz_zip_file* info = nullptr;
      if (mz_zip_reader_entry_get_info(reader, &info) != MZ_OK || !info || !info->filename)
        continue;
      if (mz_zip_reader_entry_is_dir(reader) == MZ_OK)
        continue;

      const QString raw_name = QString::fromUtf8(info->filename);
      QString clean_rel;
      if (!IsSafeRelativeZipEntry(raw_name, clean_rel))
      {
        ++skipped_entries;
        continue;
      }
      if (info->uncompressed_size < 0 || info->uncompressed_size > kMaxSingleExtractedBytes)
      {
        ModalMessageBox::critical(
            this, HaokeWin::Tr("安全校验拦截", "Security Check Blocked"),
            HaokeWin::Tr("压缩包内包含超限单文件（%1），已中止恢复。",
                         "Archive contains an oversized entry (%1); restore aborted.")
                .arg(raw_name));
        return;
      }
      total_uncompressed += info->uncompressed_size;
      if (total_uncompressed > kMaxTotalExtractedBytes)
      {
        ModalMessageBox::critical(
            this, HaokeWin::Tr("安全校验拦截", "Security Check Blocked"),
            HaokeWin::Tr("压缩包总解压体积超过 512 MB 安全上限，已中止恢复。",
                         "Total uncompressed size exceeds the 512 MB safety cap; restore aborted."));
        return;
      }
      ++valid_entries;
    } while (mz_zip_reader_goto_next_entry(reader) == MZ_OK);
  }

  if (valid_entries == 0)
  {
    ModalMessageBox::warning(
        this, HaokeWin::Tr("未发现可恢复文件", "No Valid Entries"),
        HaokeWin::Tr("此 ZIP 中未找到 Config / GC / Wii/title / StateSaves / GameSettings / HaokeCovers 数据。",
                     "No restorable Config/GC/Wii/StateSaves/GameSettings/HaokeCovers entries found."));
    return;
  }

  if (ModalMessageBox::question(
          this, HaokeWin::Tr("确认安全合并恢复", "Confirm Safe Merge Restore"),
          HaokeWin::Tr("将合并恢复 %1 个文件（跳过 %2 个无关或越界条目）到当前浩科数据目录，已有同名存档将被覆盖。是否继续？",
                       "Merge-restore %1 validated files (%2 skipped) into the current Haoke data folder? Existing files with identical paths will be overwritten.")
              .arg(valid_entries)
              .arg(skipped_entries)) != QMessageBox::Yes)
  {
    return;
  }

  // Pass 2: extract validated entries safely into canonicalized user directory.
  const QString user_root = QDir::cleanPath(QString::fromStdString(File::GetUserPath(D_USER_IDX)));
  const QString user_root_prefix = user_root + QLatin1Char('/');

  int restored_count = 0;
  if (mz_zip_reader_goto_first_entry(reader) == MZ_OK)
  {
    do
    {
      mz_zip_file* info = nullptr;
      if (mz_zip_reader_entry_get_info(reader, &info) != MZ_OK || !info || !info->filename)
        continue;
      if (mz_zip_reader_entry_is_dir(reader) == MZ_OK)
        continue;

      const QString raw_name = QString::fromUtf8(info->filename);
      QString clean_rel;
      if (!IsSafeRelativeZipEntry(raw_name, clean_rel))
        continue;

      const QString dest_path = QDir::cleanPath(user_root_prefix + clean_rel);
      if (!dest_path.startsWith(user_root_prefix, Qt::CaseInsensitive))
        continue;

      QDir().mkpath(QFileInfo(dest_path).absolutePath());
      const std::string dest_utf8 = dest_path.toStdString();
      if (mz_zip_reader_entry_save_file(reader, dest_utf8.c_str()) == MZ_OK)
        ++restored_count;
    } while (mz_zip_reader_goto_next_entry(reader) == MZ_OK);
  }

  AppendLog(HaokeWin::Tr("✓ 安全合并恢复完成：共还原 %1 个文件（跳过 %2 项），建议重启模拟器使全部配置生效。",
                         "✓ Safe merge-restore complete: %1 files restored (%2 skipped). Restart recommended for all settings.")
                .arg(restored_count)
                .arg(skipped_entries));
  ModalMessageBox::information(
      this, HaokeWin::Tr("恢复完成", "Restore Complete"),
      HaokeWin::Tr("已成功恢复 %1 个文件！建议重启海豚模拟器以刷新全部配置与封面。",
                   "Restored %1 files! Restart Dolphin Emulator to reload all settings and covers.")
          .arg(restored_count));
}
