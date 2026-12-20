// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeSaveStatesDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>
#include <QScreen>
#include <QScrollArea>

#include <algorithm>

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"

HaokeSaveStatesDialog::HaokeSaveStatesDialog(const QString& game_id, const QString& game_title,
                                             bool emulation_running, Callbacks callbacks,
                                             QWidget* parent)
    : QDialog(parent), m_game_id(game_id), m_game_title(game_title),
      m_running(emulation_running), m_callbacks(std::move(callbacks))
{
  setWindowTitle(HaokeWin::Tr("6 槽可视化即时存档墙", "6-Slot Visual Save States"));
  const auto area = (parent ? parent->screen() : screen())->availableGeometry();
  const bool compact = area.height() < 825;
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(12, 10, 12, 10);
  outer->setSpacing(8);
  auto* scroll = new QScrollArea(this);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  auto* body = new QWidget(scroll);
  auto* root = new QVBoxLayout(body);
  root->setContentsMargins(2, 2, 2, 2);
  root->setSpacing(compact ? 6 : 12);
  scroll->setWidget(body);
  outer->addWidget(scroll, 1);

  // Header bar: Game title + Quick Slot selector + Exit Auto-Save checkbox
  auto* header = new QFrame(this);
  header->setProperty("haokeCard", true);
  auto* header_layout = new QHBoxLayout(header);
  header_layout->setContentsMargins(12, compact ? 6 : 12, 12, compact ? 6 : 12);
  header_layout->setSpacing(12);

  auto* title_box = new QVBoxLayout;
  title_box->setSpacing(2);
  auto* title_lbl = new QLabel(
      m_game_title.isEmpty() ? m_game_id : m_game_title, header);
  title_lbl->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
  auto* sub_lbl = new QLabel(
      QStringLiteral("ID: %1 · %2")
          .arg(m_game_id,
               m_running ? HaokeWin::Tr("游戏运行中（可直接存/读）", "Running (Save & Load ready)")
                         : HaokeWin::Tr("未运行（点击读取将直接启动游戏并读档）",
                                        "Not running (Load will boot game into state)")),
      header);
  sub_lbl->setStyleSheet(QStringLiteral("font-size: 12px; color: #60687C;"));
  title_lbl->setTextFormat(Qt::PlainText);
  title_lbl->setToolTip(title_lbl->text());
  title_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  sub_lbl->setTextFormat(Qt::PlainText);
  sub_lbl->setWordWrap(true);
  title_box->addWidget(title_lbl);
  title_box->addWidget(sub_lbl);
  header_layout->addLayout(title_box, 1);

  auto* slot_lbl = new QLabel(HaokeWin::Tr("快捷存读槽位：", "Quick Slot:"), header);
  m_quick_slot_combo = new QComboBox(header);
  m_quick_slot_combo->addItem(HaokeWin::Tr("快捷槽位 (10)", "Quick slot 10"), 10);
  for (int i = 1; i <= 6; ++i)
    m_quick_slot_combo->addItem(HaokeWin::Tr("槽位 %1", "Slot %1").arg(i), i);
  const int cur_quick = HaokeWin::GetQuickStateSlot();
  const int qidx = m_quick_slot_combo->findData(cur_quick);
  if (qidx >= 0)
    m_quick_slot_combo->setCurrentIndex(qidx);
  connect(m_quick_slot_combo, &QComboBox::currentIndexChanged, this, [this](int idx) {
    HaokeWin::SetQuickStateSlot(m_quick_slot_combo->itemData(idx).toInt());
    if (m_callbacks.on_settings_changed)
      m_callbacks.on_settings_changed();
  });

  m_auto_save_check = new QCheckBox(
      HaokeWin::Tr("独立保存退出进度", "Save separately on exit"), header);
  m_auto_save_check->setChecked(HaokeWin::IsAutoSaveOnExitEnabled());
  connect(m_auto_save_check, &QCheckBox::toggled, this, [this](bool checked) {
    HaokeWin::SetAutoSaveOnExitEnabled(checked);
    if (m_callbacks.on_settings_changed)
      m_callbacks.on_settings_changed();
  });

  header_layout->addWidget(slot_lbl);
  header_layout->addWidget(m_quick_slot_combo);
  header_layout->addWidget(m_auto_save_check);
  root->addWidget(header);

  auto* exit_row = new QHBoxLayout;
  m_exit_preview = new QLabel(this);
  m_exit_preview->setFixedSize(72, 40);
  m_exit_status = new QLabel(this);
  m_exit_load = new QPushButton(HaokeWin::Tr("读取退出存档", "Load exit save"), this);
  exit_row->addWidget(m_exit_preview);
  exit_row->addWidget(m_exit_status, 1);
  exit_row->addWidget(m_exit_load);
  connect(m_exit_load, &QPushButton::clicked, this, [this] {
    if (m_callbacks.load_slot && ConfirmSlot(HaokeWin::EXIT_SLOT, false))
    {
      m_callbacks.load_slot(HaokeWin::EXIT_SLOT);
      accept();
    }
  });
  root->addLayout(exit_row);

  // Slot 10 remains available for legacy states and explicit quick saves.
  auto* auto_strip = new QFrame(this);
  auto_strip->setProperty("haokeCard", true);
  auto* strip_layout = new QHBoxLayout(auto_strip);
  strip_layout->setContentsMargins(12, compact ? 6 : 10, 12, compact ? 6 : 10);
  strip_layout->setSpacing(10);

  auto* slot10_title = new QLabel(
      HaokeWin::Tr("快捷存档（第 10 槽）", "Quick save (slot 10)"),
      auto_strip);
  slot10_title->setStyleSheet(QStringLiteral("font-weight: 700;"));
  m_slot10_status = new QLabel(auto_strip);
  m_slot10_status->setStyleSheet(QStringLiteral("color: #60687C;"));

  m_slot10_save = new QPushButton(HaokeWin::Tr("存到槽位 10", "Save Slot 10"), auto_strip);
  m_slot10_load = new QPushButton(HaokeWin::Tr("读取槽位 10", "Load Slot 10"), auto_strip);
  m_slot10_load->setProperty("haokeRole", QStringLiteral("primary"));
  m_slot10_delete = new QPushButton(HaokeWin::Tr("删除", "Delete"), auto_strip);
  m_slot10_delete->setProperty("haokeRole", QStringLiteral("danger"));

  connect(m_slot10_save, &QPushButton::clicked, this, [this] {
    if (m_callbacks.save_slot && ConfirmSlot(10, true))
      m_callbacks.save_slot(10);
    RefreshSlots();
  });
  connect(m_slot10_load, &QPushButton::clicked, this, [this] {
    if (m_callbacks.load_slot && ConfirmSlot(10, false))
    {
      m_callbacks.load_slot(10);
      accept();
    }
  });
  connect(m_slot10_delete, &QPushButton::clicked, this, [this] {
    if (ModalMessageBox::question(this, HaokeWin::Tr("删除第 10 槽", "Delete slot 10"),
        HaokeWin::Tr("确认删除快捷存档？旧版退出进度也可能保存在这里。",
                     "Delete the quick save? This may contain a legacy exit save."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
      return;
    const QString state_path = HaokeWin::GetSaveStateSlotPath(m_game_id, 10);
    const QString thumb_path = HaokeWin::GetSaveStateThumbPath(m_game_id, 10);
    if (QFile::remove(state_path))
      QFile::remove(thumb_path);
    else
      ModalMessageBox::warning(this, windowTitle(), HaokeWin::Tr("删除存档失败", "Cannot delete save"));
    RefreshSlots();
  });

  strip_layout->addWidget(slot10_title);
  strip_layout->addWidget(m_slot10_status, 1);
  strip_layout->addWidget(m_slot10_save);
  strip_layout->addWidget(m_slot10_load);
  strip_layout->addWidget(m_slot10_delete);
  root->addWidget(auto_strip);

  // 2 x 3 Visual SaveState Card Wall (Slots 1..6)
  auto* grid = new QGridLayout;
  const int columns = area.width() >= 860 ? 3 : 2;
  grid->setSpacing(compact ? 8 : 12);
  for (int i = 0; i < 6; ++i)
  {
    grid->addWidget(BuildSlotCard(i + 1, m_cards[i]), i / columns, i % columns);
  }
  root->addLayout(grid, 1);

  // Footer
  auto* footer = new QHBoxLayout;
  auto* tip = new QLabel(
      HaokeWin::Tr("提示：存盘时自动捕获当前画面缩略图；可随时通过工具栏「快存 / 快读」一键操作。",
                   "Tip: Gameplay thumbnails are captured automatically on save; use toolbar Quick Save / Load anytime."),
      this);
  tip->setStyleSheet(QStringLiteral("font-size: 12px; color: #60687C;"));
  auto* close_btn = new QPushButton(HaokeWin::Tr("关闭", "Close"), this);
  connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);
  footer->addWidget(tip, 1);
  footer->addWidget(close_btn);
  tip->setWordWrap(true);
  outer->addLayout(footer);
  close_btn->setDefault(true);
  for (auto* button : body->findChildren<QPushButton*>())
  {
    button->setAutoDefault(false);
    button->setStyleSheet(QStringLiteral("QPushButton:disabled { background: #e5e8ee; color: #7d8698; "
                                        "border-color: #d7dbe4; }"));
  }
  // Keep Close accessible even on laptops with high display scaling.
  resize(std::min(906, area.width() - 36), std::min(758, area.height() - 56));

  RefreshSlots();
}

QWidget* HaokeSaveStatesDialog::BuildSlotCard(int slot, SlotCardWidgets& out)
{
  auto* card = new QFrame(this);
  card->setProperty("haokeCard", true);
  card->setMinimumWidth(248);

  auto* layout = new QVBoxLayout(card);
  const int available = (parentWidget() ? parentWidget()->screen() : screen())->availableGeometry().height();
  const bool compact = available < 825;
  const int inset = compact ? 7 : 12;
  layout->setContentsMargins(inset, inset, inset, inset);
  layout->setSpacing(compact ? 4 : 8);

  out.thumb_label = new QLabel(card);
  out.thumb_label->setFixedSize(224, std::clamp((available - 478) / 2, 64, 126));
  out.thumb_label->setAlignment(Qt::AlignCenter);
  out.thumb_label->setStyleSheet(
      QStringLiteral("border-radius: 10px; background-color: #202534; color: #8A94AB; font-weight: 600;"));
  layout->addWidget(out.thumb_label, 0, Qt::AlignHCenter);

  auto* meta_row = new QHBoxLayout;
  out.title_label = new QLabel(HaokeWin::Tr("槽位 %1", "Slot %1").arg(slot), card);
  out.title_label->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 14px;"));
  out.time_label = new QLabel(card);
  out.time_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  out.time_label->setStyleSheet(QStringLiteral("font-size: 11px; color: #60687C;"));
  meta_row->addWidget(out.title_label);
  meta_row->addWidget(out.time_label, 1);
  layout->addLayout(meta_row);

  auto* btn_row = new QHBoxLayout;
  btn_row->setSpacing(6);
  out.save_btn = new QPushButton(HaokeWin::Tr("保存", "Save"), card);
  out.load_btn = new QPushButton(HaokeWin::Tr("读取", "Load"), card);
  out.load_btn->setProperty("haokeRole", QStringLiteral("primary"));
  out.delete_btn = new QPushButton(HaokeWin::Tr("删", "Del"), card);
  out.delete_btn->setProperty("haokeRole", QStringLiteral("danger"));
  out.delete_btn->setFixedWidth(44);

  connect(out.save_btn, &QPushButton::clicked, this, [this, slot] {
    if (m_callbacks.save_slot && ConfirmSlot(slot, true))
      m_callbacks.save_slot(slot);
    RefreshSlots();
  });
  connect(out.load_btn, &QPushButton::clicked, this, [this, slot] {
    if (m_callbacks.load_slot && ConfirmSlot(slot, false))
    {
      m_callbacks.load_slot(slot);
      accept();
    }
  });
  connect(out.delete_btn, &QPushButton::clicked, this, [this, slot] {
    if (ModalMessageBox::question(
            this, HaokeWin::Tr("删除存档槽位", "Delete Save State"),
            HaokeWin::Tr("确认删除槽位 %1 的即时存档吗？", "Delete save state in Slot %1?").arg(slot),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) ==
        QMessageBox::Yes)
    {
      if (QFile::remove(HaokeWin::GetSaveStateSlotPath(m_game_id, slot)))
        QFile::remove(HaokeWin::GetSaveStateThumbPath(m_game_id, slot));
      else
        ModalMessageBox::warning(this, windowTitle(), HaokeWin::Tr("删除存档失败", "Cannot delete save"));
      RefreshSlots();
    }
  });

  btn_row->addWidget(out.save_btn, 1);
  btn_row->addWidget(out.load_btn, 1);
  btn_row->addWidget(out.delete_btn);
  layout->addLayout(btn_row);

  return card;
}

QString HaokeSaveStatesDialog::FormatRelativeTime(const QString& file_path) const
{
  const QFileInfo fi(file_path);
  if (!fi.exists())
    return HaokeWin::Tr("空槽位", "Empty");
  const QDateTime dt = fi.lastModified();
  const qint64 secs = dt.secsTo(QDateTime::currentDateTime());
  QString rel;
  if (secs < 60)
    rel = HaokeWin::Tr("刚刚", "Just now");
  else if (secs < 3600)
    rel = HaokeWin::Tr("%1 分钟前", "%1m ago").arg(secs / 60);
  else if (secs < 86400)
    rel = HaokeWin::Tr("%1 小时前", "%1h ago").arg(secs / 3600);
  else
    return dt.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
  return QStringLiteral("%1 · %2").arg(dt.toString(QStringLiteral("MM-dd HH:mm")), rel);
}

bool HaokeSaveStatesDialog::ConfirmSlot(int slot, bool save)
{
  if (!HaokeWin::HasSaveStateSlot(m_game_id, slot))
    return save;
  if (!m_running && !save)
    return true;
  const auto label = slot == HaokeWin::EXIT_SLOT ? HaokeWin::Tr("退出存档", "Exit save") :
                     HaokeWin::Tr("第 %1 槽", "Slot %1").arg(slot);
  const auto time = FormatRelativeTime(HaokeWin::GetSaveStateSlotPath(m_game_id, slot));
  return ModalMessageBox::question(this, label,
      (save ? HaokeWin::Tr("覆盖这份存档？", "Overwrite this save?") :
              HaokeWin::Tr("读取后将丢失当前未保存的进度，继续吗？",
                           "Loading will replace unsaved progress. Continue?")) +
      QStringLiteral("\n") + time, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

void HaokeSaveStatesDialog::RefreshSlots()
{
  const auto exit_path = HaokeWin::GetSaveStateSlotPath(m_game_id, HaokeWin::EXIT_SLOT);
  const bool has_exit = HaokeWin::HasSaveStateSlot(m_game_id, HaokeWin::EXIT_SLOT);
  m_exit_load->setEnabled(has_exit);
  m_exit_status->setText(has_exit ? HaokeWin::Tr("上次退出 · %1", "Last exit · %1").arg(FormatRelativeTime(exit_path)) :
      HaokeWin::Tr("暂无独立退出存档，旧版进度请查看第 10 槽", "No exit save yet. Check slot 10 for legacy progress."));
  m_exit_preview->clear();
  if (has_exit)
  {
    QPixmap image(HaokeWin::GetSaveStateThumbPath(m_game_id, HaokeWin::EXIT_SLOT));
    if (!image.isNull())
      m_exit_preview->setPixmap(image.scaled(m_exit_preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
  }
  // Update Slot 10
  const QString s10_path = HaokeWin::GetSaveStateSlotPath(m_game_id, 10);
  const bool s10_exists = HaokeWin::HasSaveStateSlot(m_game_id, 10);
  m_slot10_status->setText(s10_exists ? FormatRelativeTime(s10_path)
                                      : HaokeWin::Tr("暂无快捷存档", "No quick save yet"));
  m_slot10_save->setEnabled(m_running);
  m_slot10_load->setEnabled(s10_exists);
  m_slot10_delete->setEnabled(s10_exists);

  // Update Slots 1..6
  for (int i = 0; i < 6; ++i)
  {
    const int slot = i + 1;
    auto& w = m_cards[i];
    const QString state_path = HaokeWin::GetSaveStateSlotPath(m_game_id, slot);
    const QString thumb_path = HaokeWin::GetSaveStateThumbPath(m_game_id, slot);
    const bool exists = HaokeWin::HasSaveStateSlot(m_game_id, slot);

    w.time_label->setText(exists ? FormatRelativeTime(state_path) : HaokeWin::Tr("空槽位", "Empty"));
    w.save_btn->setEnabled(m_running);
    w.load_btn->setEnabled(exists);
    w.delete_btn->setEnabled(exists);

    if (exists && QFileInfo::exists(thumb_path))
    {
      QPixmap px(thumb_path);
      if (!px.isNull())
      {
        const QPixmap scaled = px.scaled(w.thumb_label->size(), Qt::KeepAspectRatio,
                                         Qt::SmoothTransformation);
        QPixmap rounded(w.thumb_label->size());
        rounded.fill(Qt::transparent);
        QPainter p(&rounded);
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath clip;
        clip.addRoundedRect(rounded.rect(), 10, 10);
        p.setClipPath(clip);
        p.drawPixmap((rounded.width() - scaled.width()) / 2,
                     (rounded.height() - scaled.height()) / 2, scaled);
        w.thumb_label->setPixmap(rounded);
        continue;
      }
    }

    w.thumb_label->setPixmap(QPixmap());
    w.thumb_label->setText(exists ? HaokeWin::Tr("已有存档\n（无缩略图）", "State Saved\n(No Preview)")
                                  : HaokeWin::Tr("空槽位 %1", "Empty Slot %1").arg(slot));
  }
}
