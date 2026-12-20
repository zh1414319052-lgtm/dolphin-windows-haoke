// Copyright 2016 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/AboutDialog.h"

#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtGlobal>
#ifdef HAVE_SDL3
#include <SDL3/SDL_version.h>
#endif

#include "Common/Version.h"

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/Resources.h"

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent)
{
  setWindowTitle(
      HaokeWin::Tr("关于海豚模拟器", "About Dolphin Emulator"));

  QString branch_str = QString::fromStdString(Common::GetScmBranchStr());
  const int commits_ahead = Common::GetScmCommitsAheadMaster();
  if (!HaokeWin::IS_QA_BUILD || branch_str.isEmpty() || branch_str == QStringLiteral("HEAD"))
    branch_str = QStringLiteral("haoke-windows");
  else if (commits_ahead > 0)
  {
    branch_str = tr("%1 (%2)").arg(
        branch_str,
        tr("%1 commit(s) ahead of %2").arg(commits_ahead).arg(QStringLiteral("master")));
  }

#ifdef HAVE_SDL3
  const int sdl_version = SDL_GetVersion();
  QString sdl_str = QString::fromStdString("%1.%2.%3")
                        .arg(SDL_VERSIONNUM_MAJOR(sdl_version))
                        .arg(SDL_VERSIONNUM_MINOR(sdl_version))
                        .arg(SDL_VERSIONNUM_MICRO(sdl_version));
#endif

  const QString app_title = HaokeWin::IsChineseUI()
                                ? QStringLiteral("海豚模拟器 <span style='font-size:15pt;color:#60687C;'>Dolphin Emulator</span>")
                                : QStringLiteral("Dolphin Emulator");

  const QString text =
      QStringLiteral(R"(
<p style='font-size:26pt; font-weight:700; margin-bottom:4px;'>%APP_TITLE%</p>

<p style='font-size:14pt; font-weight:600; color:#5A4FCF; margin-top:0px;'>%HAOKE_VERSION%</p>

<p style='font-size: small;'>
%UPSTREAM_VERSION%<br>
%BRANCH%<br>
%REVISION%<br>
%QT_VERSION% · %SDL_VERSION%
</p>

<p>
%ABOUT_DOLPHIN%
</p>

<p>
%GAMES_YOU_OWN%
</p>

<p>
<a href='https://dolphin-emu.org/'>%OFFICIAL_SITE%</a> |
<a href='https://github.com/dolphin-emu/dolphin/blob/master/COPYING'>%LICENSE%</a> |
<a href='https://github.com/dolphin-emu/dolphin/graphs/contributors'>%AUTHORS%</a> |
<a href='https://forums.dolphin-emu.org/'>%SUPPORT%</a>
</p>
)")
          .replace(QStringLiteral("%APP_TITLE%"), app_title)
          .replace(QStringLiteral("%HAOKE_VERSION%"),
                   QString::fromUtf8(HaokeWin::HAOKE_VERSION_STR))
          .replace(QStringLiteral("%UPSTREAM_VERSION%"),
                   HaokeWin::Tr("上游版本：%1", "Upstream: %1")
                       .arg(QString::fromUtf8(HaokeWin::UPSTREAM_VERSION)))
          .replace(QStringLiteral("%BRANCH%"), tr("Branch: %1").arg(branch_str))
          .replace(QStringLiteral("%REVISION%"),
                   HaokeWin::Tr("上游修订：%1", "Upstream revision: %1")
                       .arg(QStringLiteral("3a5b3743b18d")))
          .replace(QStringLiteral("%QT_VERSION%"),
                   tr("Using Qt %1").arg(QStringLiteral(QT_VERSION_STR)))
#ifdef HAVE_SDL3
          .replace(QStringLiteral("%SDL_VERSION%"), tr("Using SDL %1").arg(sdl_str))
#else
          .replace(QStringLiteral("%SDL_VERSION%"), tr("SDL disabled"))
#endif
          .replace(QStringLiteral("%ABOUT_DOLPHIN%"),
                   tr("Dolphin is a free and open-source GameCube and Wii emulator."))
          .replace(QStringLiteral("%GAMES_YOU_OWN%"),
                   tr("This software should not be used to play games you do not legally own."))
          .replace(QStringLiteral("%OFFICIAL_SITE%"),
                   HaokeWin::Tr("Dolphin 官网", "Official Website"))
          .replace(QStringLiteral("%LICENSE%"), tr("License"))
          .replace(QStringLiteral("%AUTHORS%"), tr("Authors"))
          .replace(QStringLiteral("%SUPPORT%"), tr("Support"));

  QLabel* text_label = new QLabel(text);
  text_label->setWordWrap(true);
  text_label->setTextInteractionFlags(Qt::TextBrowserInteraction);
  text_label->setOpenExternalLinks(true);

  // Haoke Community Attribution Card + single external Haoke Tools entry (https://haoke.org)
  auto* haoke_card = new QFrame(this);
  haoke_card->setProperty("haokeCard", true);
  auto* haoke_layout = new QVBoxLayout(haoke_card);
  haoke_layout->setContentsMargins(16, 12, 16, 12);
  haoke_layout->setSpacing(8);

  auto* haoke_desc = new QLabel(
      HaokeWin::Tr(
          "基于 Dolphin 开源项目（GPL-2.0-or-later）的社区体验优化版本，并非 Dolphin 官方发行版。"
          "使用 Noto Sans SC 字体（SIL OFL 1.1）及独立数据目录。需 Windows 10 1903 或更高版本（x64）。检查更新后，请在下载页获取安装包。",
          "Community-enhanced build based on the open-source Dolphin project (GPL-2.0-or-later), "
          "not an official Dolphin release. Bundles commercial-free Noto Sans SC (SIL OFL 1.1) "
          "and uses an isolated data directory. Requires Windows 10 1903 or later (x64). Updates open the download page for the installer."),
      haoke_card);
  haoke_desc->setWordWrap(true);

  // Keep the upstream credits and link the corresponding community source for this build.
  const auto source_root =
      QStringLiteral("https://github.com/zh1414319052-lgtm/dolphin-windows-haoke");
  const auto source_ref = HaokeWin::IS_QA_BUILD ? QStringLiteral("haoke-windows") :
                                                QString::fromUtf8(HaokeWin::HAOKE_VERSION_STR);
  auto* source_links = new QLabel(
      QStringLiteral("<a href='%1/tree/%2'>%3</a> · "
                     "<a href='%1/blob/%2/LICENSES/GPL-2.0-or-later.txt'>GPL-2.0-or-later</a>")
          .arg(source_root, source_ref, HaokeWin::Tr("浩科版源码", "Haoke source code")),
      haoke_card);
  source_links->setWordWrap(true);
  source_links->setTextInteractionFlags(Qt::TextBrowserInteraction);
  source_links->setOpenExternalLinks(true);

  auto* haoke_btn_row = new QHBoxLayout;
  auto* haoke_site_btn =
      new QPushButton(HaokeWin::Tr("浩科工具站 (haoke.org)", "Haoke Tools (haoke.org)"), haoke_card);
  haoke_site_btn->setProperty("haokeRole", QStringLiteral("primary"));
  connect(haoke_site_btn, &QPushButton::clicked, this, [this] {
    if (!QDesktopServices::openUrl(QUrl(QString::fromUtf8(HaokeWin::HAOKE_SITE_URL))))
    {
      ModalMessageBox::warning(
          this, HaokeWin::Tr("无法打开浏览器", "Unable to Open Browser"),
          HaokeWin::Tr("未能启动系统默认浏览器，请手动访问：https://haoke.org",
                       "Could not launch the system browser. Please visit https://haoke.org"));
    }
  });
  haoke_btn_row->addWidget(haoke_site_btn);

  auto* check_update_btn = new QPushButton(
      HaokeWin::Tr("🔄 检查浩科版更新", "🔄 Check for Haoke Updates"), haoke_card);
  connect(check_update_btn, &QPushButton::clicked, this,
          &AboutDialog::CheckHaokeUpdatesRequested);
  haoke_btn_row->addWidget(check_update_btn);

  haoke_btn_row->addStretch(1);

  haoke_layout->addWidget(haoke_desc);
  haoke_layout->addWidget(source_links);
  haoke_layout->addLayout(haoke_btn_row);

  QLabel* copyright = new QLabel(
      QStringLiteral("<small>%1</small>")
          .arg(tr("\u00A9 2003-2024+ Dolphin Team. \u201cGameCube\u201d and \u201cWii\u201d are "
                  "trademarks of Nintendo. Dolphin is not affiliated with Nintendo in any way.")));
  copyright->setWordWrap(true);

  QLabel* logo = new QLabel();
  logo->setPixmap(Resources::GetAppIcon().pixmap(164, 164));
  logo->setContentsMargins(16, 0, 24, 0);
  logo->setAlignment(Qt::AlignTop | Qt::AlignHCenter);

  QVBoxLayout* main_layout = new QVBoxLayout;
  main_layout->setContentsMargins(20, 18, 20, 16);
  main_layout->setSpacing(12);
  QHBoxLayout* h_layout = new QHBoxLayout;

  setLayout(main_layout);
  setMinimumWidth(620);
  main_layout->setSizeConstraint(QLayout::SetFixedSize);
  main_layout->addLayout(h_layout);
  main_layout->addWidget(haoke_card);
  main_layout->addWidget(copyright);
  copyright->setAlignment(Qt::AlignCenter);
  copyright->setContentsMargins(0, 6, 0, 0);

  h_layout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  h_layout->addWidget(logo);
  h_layout->addWidget(text_label, 1);
}
