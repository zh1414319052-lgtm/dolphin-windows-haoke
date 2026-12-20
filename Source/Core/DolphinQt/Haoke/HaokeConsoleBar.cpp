// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeConsoleBar.h"

#include <QButtonGroup>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>

#include "DolphinQt/Haoke/HaokeWindows.h"

HaokeConsoleBar::HaokeConsoleBar(QWidget* parent) : QFrame(parent)
{
  setObjectName(QStringLiteral("haokeConsoleBar"));
  setFixedHeight(40);

  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(10, 4, 10, 4);
  layout->setSpacing(5);

  // Platform segmented pills with live counts
  m_platform_group = new QButtonGroup(this);
  m_platform_group->setExclusive(true);

  m_btn_all_platforms = MakePillButton(HaokeWin::Tr("全部", "All"), true);
  m_btn_gc = MakePillButton(QStringLiteral("GameCube"), true);
  m_btn_wii = MakePillButton(QStringLiteral("Wii"), true);
  m_btn_wiiware = MakePillButton(QStringLiteral("WiiWare"), true);

  m_platform_group->addButton(m_btn_all_platforms, static_cast<int>(PlatformFilter::All));
  m_platform_group->addButton(m_btn_gc, static_cast<int>(PlatformFilter::GameCube));
  m_platform_group->addButton(m_btn_wii, static_cast<int>(PlatformFilter::Wii));
  m_platform_group->addButton(m_btn_wiiware, static_cast<int>(PlatformFilter::WiiWare));
  m_btn_all_platforms->setChecked(true);

  connect(m_platform_group, &QButtonGroup::idClicked, this, [this](int id) {
    emit PlatformFilterChanged(static_cast<PlatformFilter>(id));
  });

  layout->addWidget(m_btn_all_platforms);
  layout->addWidget(m_btn_gc);
  layout->addWidget(m_btn_wii);
  layout->addWidget(m_btn_wiiware);

  auto* sep1 = new QFrame(this);
  sep1->setFrameShape(QFrame::VLine);
  sep1->setFixedHeight(22);
  layout->addWidget(sep1);

  // Status filter pills: All / Favorites / Recent
  m_status_group = new QButtonGroup(this);
  m_status_group->setExclusive(true);

  m_btn_status_all = MakePillButton(HaokeWin::Tr("全部库", "Library"), true);
  m_btn_status_fav = MakePillButton(HaokeWin::Tr("★ 收藏", "★ Favorites"), true);
  m_btn_status_recent = MakePillButton(HaokeWin::Tr("最近", "Recent"), true);

  m_status_group->addButton(m_btn_status_all, static_cast<int>(StatusFilter::All));
  m_status_group->addButton(m_btn_status_fav, static_cast<int>(StatusFilter::Favorites));
  m_status_group->addButton(m_btn_status_recent, static_cast<int>(StatusFilter::Recent));
  m_btn_status_all->setChecked(true);

  connect(m_status_group, &QButtonGroup::idClicked, this, [this](int id) {
    emit StatusFilterChanged(static_cast<StatusFilter>(id));
  });

  layout->addWidget(m_btn_status_all);
  layout->addWidget(m_btn_status_fav);
  layout->addWidget(m_btn_status_recent);

  layout->addSpacing(6);

  // Always-visible live search input
  m_search_edit = new QLineEdit(this);
  m_search_edit->setClearButtonEnabled(true);
  m_search_edit->setFixedHeight(27);
  m_search_edit->setMinimumWidth(140);
  m_search_edit->setMaximumWidth(250);
  m_search_edit->setPlaceholderText(
      HaokeWin::Tr("搜索游戏名称 / ID / 文件名...", "Search title / ID / file..."));
  connect(m_search_edit, &QLineEdit::textChanged, this, &HaokeConsoleBar::SearchTextChanged);
  layout->addWidget(m_search_edit, 1);

  // Quick-continue last game button
  m_btn_resume = new QPushButton(HaokeWin::Tr("▶ 继续上次进度", "▶ Continue"), this);
  m_btn_resume->setProperty("haokeRole", QStringLiteral("primary"));
  m_btn_resume->setFixedHeight(27);
  connect(m_btn_resume, &QPushButton::clicked, this, &HaokeConsoleBar::ResumeLastGameClicked);
  layout->addWidget(m_btn_resume);

  // View toggle (Grid / List) & Theme cycle (Auto / Ceramic / Titanium)
  m_btn_view = MakePillButton(QString(), false);
  connect(m_btn_view, &QPushButton::clicked, this, &HaokeConsoleBar::ToggleViewModeClicked);
  layout->addWidget(m_btn_view);

  m_btn_theme = MakePillButton(QString(), false);
  connect(m_btn_theme, &QPushButton::clicked, this, &HaokeConsoleBar::CycleThemeClicked);
  layout->addWidget(m_btn_theme);

  UpdatePlatformCounts(0, 0, 0, 0);
  UpdateResumeState();
  UpdateThemeButton();
}

QPushButton* HaokeConsoleBar::MakePillButton(const QString& text, bool checkable)
{
  auto* btn = new QPushButton(text, this);
  btn->setCheckable(checkable);
  btn->setProperty("haokeRole", QStringLiteral("pill"));
  btn->setFixedHeight(27);
  btn->setCursor(Qt::PointingHandCursor);
  return btn;
}

void HaokeConsoleBar::UpdatePlatformCounts(int total, int gc, int wii, int wiiware)
{
  m_btn_all_platforms->setText(
      total > 0 ? QStringLiteral("%1 (%2)").arg(HaokeWin::Tr("全部", "All")).arg(total)
                : HaokeWin::Tr("全部", "All"));
  m_btn_gc->setText(gc > 0 ? QStringLiteral("GameCube (%1)").arg(gc) : QStringLiteral("GameCube"));
  m_btn_wii->setText(wii > 0 ? QStringLiteral("Wii (%1)").arg(wii) : QStringLiteral("Wii"));
  m_btn_wiiware->setText(wiiware > 0 ? QStringLiteral("WiiWare (%1)").arg(wiiware)
                                     : QStringLiteral("WiiWare"));
}

void HaokeConsoleBar::UpdateResumeState()
{
  const QString last_path = HaokeWin::GetLastPlayedGamePath();
  const QString last_id = HaokeWin::GetLastPlayedGameId();
  const QString last_title = HaokeWin::GetLastPlayedGameTitle();
  const bool path_ok = !last_path.isEmpty() && QFileInfo::exists(last_path);
  const int slot = path_ok && !last_id.isEmpty() ? HaokeWin::GetResumeSlot(last_id) : -1;
  m_btn_resume->setVisible(path_ok);
  m_btn_resume->setEnabled(path_ok);
  if (path_ok)
  {
    const QString shown = last_title.isEmpty() ? QFileInfo(last_path).completeBaseName() : last_title;
    const bool exit_save = slot == HaokeWin::EXIT_SLOT;
    const auto kind = exit_save ? HaokeWin::Tr("退出存档", "Exit save") :
                                 HaokeWin::Tr("快捷槽 %1", "Quick slot %1").arg(slot);
    m_btn_resume->setText(exit_save ? HaokeWin::Tr("▶ 继续退出存档", "▶ Resume exit save") :
                          slot > 0 ? HaokeWin::Tr("▶ 继续快捷档", "▶ Resume quick save") :
                                     HaokeWin::Tr("▶ 继续上次游戏", "▶ Play last"));
    m_btn_resume->setToolTip(slot >= 0 ? QStringLiteral("%1 · %2").arg(shown, kind) : shown);
  }
}

void HaokeConsoleBar::UpdateViewButton(bool is_list_view)
{
  m_btn_view->setText(is_list_view ? HaokeWin::Tr("⊞ 封面网格", "⊞ Grid")
                                   : HaokeWin::Tr("☰ 详细列表", "☰ List"));
  m_btn_view->setToolTip(HaokeWin::Tr("切换封面收藏台与详细列表视图",
                                      "Switch between box-art Grid and detailed List view"));
}

void HaokeConsoleBar::UpdateThemeButton()
{
  const auto mode = HaokeWin::GetThemeMode();
  if (mode == HaokeWin::ThemeMode::LightCeramic)
    m_btn_theme->setText(HaokeWin::Tr("☀ 陶瓷浅色", "☀ Ceramic"));
  else if (mode == HaokeWin::ThemeMode::DarkTitanium)
    m_btn_theme->setText(HaokeWin::Tr("☾ 钛灰深色", "☾ Titanium"));
  else
    m_btn_theme->setText(HaokeWin::Tr("◐ 跟随系统", "◐ Auto"));
  m_btn_theme->setToolTip(HaokeWin::Tr("点击循环切换：跟随系统 / 陶瓷浅色 / 钛灰深色",
                                       "Cycle Scheme C theme: Auto / Light Ceramic / Dark Titanium"));
}

void HaokeConsoleBar::SetPlatformFilter(PlatformFilter filter)
{
  if (auto* btn = m_platform_group->button(static_cast<int>(filter)))
    btn->setChecked(true);
}

void HaokeConsoleBar::FocusSearch()
{
  m_search_edit->setFocus();
  m_search_edit->selectAll();
}
