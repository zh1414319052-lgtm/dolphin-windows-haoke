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

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QThread>
#include <memory>

#include "DolphinQt/Haoke/HaokeTransfer.h"
#include "Common/FileUtil.h"
#include "Common/ScopeGuard.h"
#include "Core/Core.h"
#include "Core/System.h"

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/QtUtils/DolphinFileDialog.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"

bool HaokeBackupDialog::IsSafeRelativeZipEntry(const QString& entry_name, QString& out_clean_rel)
{
  if (!HaokeTransfer::IsAllowed(entry_name))
    return false;
  out_clean_rel = entry_name;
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
          "恢复前可预览槽位和冲突，默认保留本机配置。单文件上限 128 MB，合计上限 512 MB。",
          "Backs up only Config, GC / Wii/title saves, StateSaves (with thumbnails), GameSettings "
          "(cheats & per-game INI), and HaokeCovers. Review slots and conflicts before restore. "
          "Local settings are kept by default. Limits are 128 MB per file and 512 MB total."),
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
  m_log->append(line.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
}


namespace
{
using namespace HaokeTransfer;
using HaokeWin::Tr;
template <typename F>
Result TransferTask(QWidget* parent, const QString& text, F operation)
{
  std::atomic_bool cancelled = false;
  Result result;
  QEventLoop loop;
  QProgressDialog progress(text, Tr("取消", "Cancel"), 0, 0, parent);
  progress.setWindowModality(Qt::WindowModal);
  progress.setMinimumDuration(0);
  progress.setAutoClose(false);
  QObject::connect(&progress, &QProgressDialog::canceled, &loop, [&] { cancelled.store(true); });
  std::unique_ptr<QThread> worker(QThread::create([&] { result = operation(&cancelled); }));
  QObject::connect(worker.get(), &QThread::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
  worker->start();
  progress.show();
  loop.exec();
  worker->wait();
  progress.reset();
  return result;
}

QString ErrorText(const Result& result)
{
  QString text;
  switch (result.error)
  {
  case Error::Cancelled:
    text = Tr("已取消，未提交任何文件。", "Cancelled. No files were committed.");
    break;
  case Error::Empty:
    text = Tr("没有符合条件的文件。", "No matching files.");
    break;
  case Error::Limit:
    text = Tr("超过精简备份上限。单个文件最多 128 MB，合计最多 512 MB。",
              "Compact backup limits are 128 MB per file and 512 MB in total.");
    break;
  case Error::Recovery:
    text = Tr("上次写入未完成。请解除文件占用并重新启动，保留临时恢复目录。",
              "Recovery pending. Release locked files and restart. Keep the staging folder.");
    break;
  case Error::State:
    text = Tr("即时档的游戏编号或格式不兼容。已停止恢复。",
              "A state has an incompatible game ID or format. Restore stopped.");
    break;
  case Error::Changed:
    text = Tr("压缩包或目标文件已变化，请重新预览。", "Files changed. Review the backup again.");
    break;
  case Error::Locked:
    text = Tr("文件正在使用或无法替换，请关闭占用程序后重试。",
              "A file is in use or cannot be replaced. Close other applications and retry.");
    break;
  case Error::Write:
    text = Tr("无法写入，请检查剩余空间和文件权限。",
              "Write failed. Check disk space and permissions.");
    break;
  case Error::Read:
    text = Tr("文件读取或校验失败。请确认文件完整且未被占用。",
              "Read or checksum failed. Check for damaged or locked files.");
    break;
  default:
    text = Tr("压缩包格式或文件路径无效。", "Invalid archive or file path.");
    break;
  }
  if (!result.file.isEmpty())
    text += QStringLiteral("\n") + result.file.left(180);
  return text;
}

bool ChooseTransfer(QWidget* parent, const QString& user, const Index& index, Options* options, Plan* plan)
{
  QDialog review(parent);
  review.setWindowTitle(Tr("选择要恢复的内容", "Choose what to restore"));
  review.setMinimumWidth(490);
  auto* layout = new QVBoxLayout(&review);
  layout->setSpacing(10);
  auto* source = new QComboBox(&review);
  source->addItem(Tr("旧版备份，请选择来源设备…", "Legacy ZIP. Select the source device…"), 0);
  source->addItem(Tr("安卓（第 1 槽为 .s00）", "Android (slot 1 is .s00)"), 1);
  source->addItem(Tr("Windows（第 1 槽为 .s01）", "Windows (slot 1 is .s01)"), 2);
  source->setCurrentIndex(static_cast<int>(index.origin));
  source->setEnabled(index.origin == Origin::Unknown);
  layout->addWidget(source);
  auto* tip = new QLabel(Tr("默认迁移游戏进度和手动存档，保留本机同名文件。即时档需进游戏验证兼容性。旧版第 10 槽按快捷存档处理。",
                             "Game saves and manual slots are included. Existing files are kept by default. "
                             "Verify states in-game. Legacy slot 10 is treated as a quick save."), &review);
  tip->setWordWrap(true);
  layout->addWidget(tip);
  auto check = [&](const QString& text, bool checked) {
    auto* widget = new QCheckBox(text, &review);
    widget->setChecked(checked);
    layout->addWidget(widget);
    return widget;
  };
  auto* quick = check(Tr("快捷存档（第 10 槽）", "Quick slot 10"), true);
  auto* automatic = check(Tr("退出自动存档", "Exit saves"), true);
  auto* covers = check(Tr("自定义封面", "Custom covers"), false);
  auto* config = check(Tr("配置、手柄映射与金手指", "Settings, controller mappings and cheats"), false);
  auto* replace = check(Tr("覆盖本机同名文件", "Replace files with the same name"), false);
  auto* summary = new QLabel(&review);
  summary->setTextFormat(Qt::PlainText);
  layout->addWidget(summary);
  auto* mappings = new QPlainTextEdit(&review);
  mappings->setReadOnly(true);
  mappings->setMaximumHeight(120);
  layout->addWidget(mappings);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &review);
  auto* ok = buttons->button(QDialogButtonBox::Ok);
  ok->setText(Tr("恢复所选文件", "Restore selected files"));
  buttons->button(QDialogButtonBox::Cancel)->setText(Tr("取消", "Cancel"));
  QObject::connect(buttons, &QDialogButtonBox::accepted, &review, &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &review, &QDialog::reject);
  layout->addWidget(buttons);
  const auto refresh = [&] {
    *options = {static_cast<Origin>(source->currentIndex()), replace->isChecked(),
                config->isChecked(), covers->isChecked(), quick->isChecked(), automatic->isChecked()};
    ok->setEnabled(false);
    mappings->clear();
    summary->clear();
    if (options->source == Origin::Unknown)
      return;
    const auto result = Review(user, index, *options, plan);
    if (!result.Ok())
    {
      summary->setText(ErrorText(result));
      return;
    }
    summary->setText(Tr("将写入 %1 项，同名 %2 项，跳过 %3 项", "%1 selected · %2 conflicts · %3 skipped")
                         .arg(plan->items.size()).arg(plan->conflicts).arg(plan->skipped));
    QStringList sample;
    for (const auto& entry : plan->items)
    {
      if (sample.size() >= 100)
        break;
      sample << (entry.source == entry.target ? entry.target :
                   entry.source + QStringLiteral(" → ") + entry.target);
    }
    mappings->setPlainText(sample.join(QLatin1Char('\n')));
    ok->setEnabled(!plan->items.isEmpty());
  };
  QObject::connect(source, &QComboBox::currentIndexChanged, &review, refresh);
  for (auto* c : {replace, config, covers, quick, automatic})
    QObject::connect(c, &QCheckBox::toggled, &review, refresh);
  refresh();
  return review.exec() == QDialog::Accepted && !plan->items.isEmpty();
}
}  // namespace

void HaokeBackupDialog::OnExportBackup()
{
  if (!Core::IsUninitialized(Core::System::GetInstance()))
  {
    ModalMessageBox::warning(this, Tr("停止游戏", "Stop emulation"),
                             Tr("请先停止游戏再导出。", "Stop the game before exporting."));
    return;
  }
  const QString name = QStringLiteral("Dolphin_Haoke_Windows_%1.zip")
                           .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmm")));
  const auto zip = DolphinFileDialog::getSaveFileName(
      this, Tr("保存精简备份", "Export compact backup"), name, QStringLiteral("ZIP (*.zip)"));
  if (zip.isEmpty())
    return;
  const auto user = QString::fromStdString(File::GetUserPath(D_USER_IDX));
  const auto r = TransferTask(this, Tr("正在导出并回读校验…", "Exporting and verifying…"),
                              [&](Cancel c) { return Export(user, zip, c); });
  if (!r.Ok())
  {
    AppendLog(ErrorText(r));
    ModalMessageBox::warning(this, Tr("未完成导出", "Export incomplete"), ErrorText(r));
    return;
  }
  const auto text = Tr("已校验并导出 %1 个文件。\n%2", "Verified and exported %1 files.\n%2")
                        .arg(r.written).arg(zip);
  AppendLog(text);
  ModalMessageBox::information(this, Tr("导出完成", "Export complete"), text);
}

void HaokeBackupDialog::OnImportBackup()
{
  if (!Core::IsUninitialized(Core::System::GetInstance()))
  {
    ModalMessageBox::warning(this, Tr("停止游戏", "Stop emulation"),
                             Tr("请先停止游戏再恢复。", "Stop the game before restoring."));
    return;
  }
  const auto zip = DolphinFileDialog::getOpenFileName(
      this, Tr("选择精简备份", "Open compact backup"), QString(), QStringLiteral("ZIP (*.zip)"));
  if (zip.isEmpty())
    return;
  const auto user = QString::fromStdString(File::GetUserPath(D_USER_IDX));
  Index index;
  auto r = TransferTask(this, Tr("正在校验压缩包…", "Checking the archive…"),
                        [&](Cancel c) { return Inspect(zip, &index, c); });
  if (r.Ok())
  {
    Options options;
    Plan plan;
    if (!ChooseTransfer(this, user, index, &options, &plan))
      return;
    if (!Core::IsUninitialized(Core::System::GetInstance()))
      return;
    r = TransferTask(this, Tr("正在暂存并恢复…", "Staging and restoring…"),
                     [&](Cancel c) { return Restore(user, zip, index, options, plan, c); });
  }
  if (!r.Ok())
  {
    auto message = ErrorText(r);
    if (r.error != Error::Recovery)
      message.prepend(Tr("写入 0 项。", "0 files committed. "));
    AppendLog(message);
    ModalMessageBox::warning(this, Tr("未完成恢复", "Restore incomplete"), message);
    return;
  }
  const auto text = Tr("已恢复 %1 项，跳过 %2 项。请重新启动模拟器以刷新配置和封面。",
                       "Restored %1 files, skipped %2. Restart Dolphin to refresh settings and covers.")
                        .arg(r.written).arg(r.skipped);
  AppendLog(text);
  ModalMessageBox::information(this, Tr("恢复完成", "Restore complete"), text);
}
