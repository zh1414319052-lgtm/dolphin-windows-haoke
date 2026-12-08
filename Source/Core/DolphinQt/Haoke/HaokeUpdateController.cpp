// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeUpdateController.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"
#include "DolphinQt/Settings.h"

namespace HaokeUpdate
{
namespace
{
std::int64_t NowMs()
{
  return QDateTime::currentMSecsSinceEpoch();
}

QString FormatSizeMB(std::int64_t bytes)
{
  const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
  return QString::number(mb, 'f', 2) + QStringLiteral(" MB");
}

QString LocalizedErrorSummary(const QString& code)
{
  if (code == QStringLiteral("TIMEOUT") || code == QStringLiteral("NETWORK_ERROR"))
  {
    return HaokeWin::Tr("网络连接超时或不可用，请检查网络后重试。",
                        "Network request timed out or failed. Please check your connection and try again.");
  }
  if (code == QStringLiteral("HTTP_REJECTED") || code == QStringLiteral("REDIRECT_REJECTED"))
  {
    return HaokeWin::Tr("更新服务返回了异常状态或重定向，已出于安全原因中止。",
                        "Update server returned an unexpected response or redirect; aborted for safety.");
  }
  if (code == QStringLiteral("INVALID_SIGNATURE") || code == QStringLiteral("UNTRUSTED_KEY") ||
      code == QStringLiteral("IDENTITY_MISMATCH") || code == QStringLiteral("REVISION_ROLLBACK") ||
      code == QStringLiteral("VERSION_ROLLBACK") ||
      code == QStringLiteral("REVISION_CONTENT_CHANGED"))
  {
    return HaokeWin::Tr("更新签名或身份校验未通过（错误码：%1），已拒绝不可信数据。",
                        "Signed update verification failed (code: %1). Untrusted data was rejected.")
        .arg(code);
  }
  return HaokeWin::Tr("暂时无法检查浩科版更新（错误码：%1）。",
                      "Unable to check for Haoke updates right now (code: %1).")
      .arg(code);
}
}  // namespace

HaokeUpdateController::HaokeUpdateController(QWidget* owner_window, QObject* parent)
    : QObject(parent), m_owner_window(owner_window), m_config(GetProductionConfig()),
      m_device(GetCurrentWindowsDevice()), m_scope_key(BuildScopeKey(m_config)),
      m_settings_prefix(QStringLiteral("haoke_updates/%1/").arg(BuildScopeHash(m_config)))
{
  m_retry_timer = new QTimer(this);
  m_retry_timer->setSingleShot(true);
  connect(m_retry_timer, &QTimer::timeout, this, [this] {
    if (!m_disposed && CanPromptNow() && !m_in_flight)
      StartCheck(false, nullptr);
  });
}

HaokeUpdateController::~HaokeUpdateController()
{
  m_disposed = true;
  CancelActiveWork();
}

bool HaokeUpdateController::CanPromptNow() const
{
  return !m_disposed && m_foreground && m_can_prompt;
}

void HaokeUpdateController::CancelActiveWork()
{
  ++m_generation;
  if (m_retry_timer)
    m_retry_timer->stop();
  if (m_active_cancel)
    m_active_cancel->store(true, std::memory_order_relaxed);
  m_active_cancel.reset();
  m_in_flight = false;
  m_in_flight_manual = false;
  m_in_flight_feedback_parent.clear();
  m_active_offer.reset();
}

void HaokeUpdateController::SetLifecycle(bool foreground, bool can_prompt)
{
  const bool changed = (m_foreground != foreground) || (m_can_prompt != can_prompt);
  if (changed)
  {
    const bool became_unavailable = !foreground || !can_prompt;
    m_foreground = foreground;
    m_can_prompt = can_prompt;
    if (became_unavailable)
    {
      CancelActiveWork();
    }
    else if (!HaokeWin::IS_QA_BUILD)
    {
      // Returned to safe foreground home screen: reset retry budget for this visit and check quietly.
      m_session_retry_count = 0;
      TriggerAutomaticCheck();
    }
  }
}

void HaokeUpdateController::TriggerAutomaticCheck()
{
  if (HaokeWin::IS_QA_BUILD || !CanPromptNow())
    return;
  StartCheck(false, nullptr);
}

void HaokeUpdateController::CheckManually(QWidget* dialog_parent)
{
  if (m_disposed)
    return;
  QWidget* parent = dialog_parent ? dialog_parent : m_owner_window.data();
  if (HaokeWin::IS_QA_BUILD)
  {
    ModalMessageBox::information(
        parent, HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
        HaokeWin::Tr("当前为 QA 测试版（%1），测试阶段不连接正式更新通道。",
                     "This is a QA test build (%1). Production update notifications are enabled in formal releases.")
            .arg(QString::fromUtf8(HaokeWin::HAOKE_VERSION_STR)));
    return;
  }
  StartCheck(true, parent);
}

bool HaokeUpdateController::LoadState(StoredState* out) const
{
  QSettings& s = Settings::GetQSettings();
  StoredState state;
  state.scope = m_scope_key;

  const QString saved_scope = s.value(m_settings_prefix + QStringLiteral("scope")).toString();
  if (saved_scope.isEmpty())
  {
    *out = state;
    return true;
  }
  if (saved_scope != m_scope_key)
    return false;

  if (s.contains(m_settings_prefix + QStringLiteral("cp_rev")))
  {
    Checkpoint cp;
    cp.revision = s.value(m_settings_prefix + QStringLiteral("cp_rev")).toLongLong();
    cp.digest = s.value(m_settings_prefix + QStringLiteral("cp_digest")).toString();
    cp.max_version_code = s.value(m_settings_prefix + QStringLiteral("cp_max_vc")).toLongLong();
    state.checkpoint = cp;
  }
  if (s.contains(m_settings_prefix + QStringLiteral("last_check_at")))
    state.last_check_at_ms =
        s.value(m_settings_prefix + QStringLiteral("last_check_at")).toLongLong();
  if (s.contains(m_settings_prefix + QStringLiteral("ignored_vc")))
    state.ignored_version_code =
        s.value(m_settings_prefix + QStringLiteral("ignored_vc")).toLongLong();
  if (s.contains(m_settings_prefix + QStringLiteral("prompted_vc")))
    state.prompted_version_code =
        s.value(m_settings_prefix + QStringLiteral("prompted_vc")).toLongLong();
  if (s.contains(m_settings_prefix + QStringLiteral("snoozed_vc")))
    state.snoozed_version_code =
        s.value(m_settings_prefix + QStringLiteral("snoozed_vc")).toLongLong();
  state.snoozed_until_ms =
      s.value(m_settings_prefix + QStringLiteral("snoozed_until"), 0).toLongLong();

  *out = std::move(state);
  return s.status() == QSettings::NoError;
}

bool HaokeUpdateController::SaveState(const StoredState& state) const
{
  QSettings& s = Settings::GetQSettings();
  s.setValue(m_settings_prefix + QStringLiteral("scope"), state.scope);
  if (state.checkpoint.has_value())
  {
    s.setValue(m_settings_prefix + QStringLiteral("cp_rev"),
               static_cast<qlonglong>(state.checkpoint->revision));
    s.setValue(m_settings_prefix + QStringLiteral("cp_digest"), state.checkpoint->digest);
    s.setValue(m_settings_prefix + QStringLiteral("cp_max_vc"),
               static_cast<qlonglong>(state.checkpoint->max_version_code));
  }
  if (state.last_check_at_ms.has_value())
  {
    s.setValue(m_settings_prefix + QStringLiteral("last_check_at"),
               static_cast<qlonglong>(*state.last_check_at_ms));
  }
  if (state.ignored_version_code.has_value())
  {
    s.setValue(m_settings_prefix + QStringLiteral("ignored_vc"),
               static_cast<qlonglong>(*state.ignored_version_code));
  }
  if (state.prompted_version_code.has_value())
  {
    s.setValue(m_settings_prefix + QStringLiteral("prompted_vc"),
               static_cast<qlonglong>(*state.prompted_version_code));
  }
  if (state.snoozed_version_code.has_value())
  {
    s.setValue(m_settings_prefix + QStringLiteral("snoozed_vc"),
               static_cast<qlonglong>(*state.snoozed_version_code));
  }
  else
  {
    s.remove(m_settings_prefix + QStringLiteral("snoozed_vc"));
  }
  s.setValue(m_settings_prefix + QStringLiteral("snoozed_until"),
             static_cast<qlonglong>(state.snoozed_until_ms));
  s.sync();
  return s.status() == QSettings::NoError;
}

void HaokeUpdateController::ScheduleForegroundRetry(std::int64_t delay_ms)
{
  if (!CanPromptNow() || m_session_retry_count >= 2)
    return;
  ++m_session_retry_count;
  const std::int64_t min_delay = (m_session_retry_count == 1) ? 60'000 : 300'000;
  const int bounded = static_cast<int>(std::max(delay_ms, min_delay));
  m_retry_timer->start(bounded);
}

void HaokeUpdateController::StartCheck(bool manual, QPointer<QWidget> feedback_parent)
{
  if (m_disposed)
    return;
  if (!manual && !CanPromptNow())
    return;

  if (m_in_flight)
  {
    // Single-flight: promote to manual feedback if user clicked while automatic check is running.
    if (manual)
    {
      m_in_flight_manual = true;
      if (feedback_parent)
        m_in_flight_feedback_parent = feedback_parent;
    }
    return;
  }

  StoredState state;
  if (!LoadState(&state))
  {
    if (manual)
    {
      ModalMessageBox::warning(feedback_parent ? feedback_parent.data() : m_owner_window.data(),
                               HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                               LocalizedErrorSummary(QStringLiteral("INVALID_STORED_STATE")));
    }
    return;
  }

  const std::int64_t now_ms = NowMs();
  std::int64_t retry_after = 0;
  if (!manual && IsAutomaticThrottled(state, now_ms, &retry_after))
  {
    ScheduleForegroundRetry(retry_after);
    return;
  }

  state.last_check_at_ms = now_ms;
  if (!SaveState(state))
  {
    if (manual)
    {
      ModalMessageBox::warning(feedback_parent ? feedback_parent.data() : m_owner_window.data(),
                               HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                               LocalizedErrorSummary(QStringLiteral("STORAGE_UNAVAILABLE")));
    }
    return;
  }

  m_active_offer.reset();
  if (m_retry_timer)
    m_retry_timer->stop();

  m_in_flight = true;
  m_in_flight_manual = manual;
  m_in_flight_feedback_parent = feedback_parent;
  const std::uint64_t gen = m_generation;
  auto cancel = std::make_shared<std::atomic<bool>>(false);
  m_active_cancel = cancel;

  const QString url = BuildFeedUrl(m_config);
  QPointer<HaokeUpdateController> self(this);

  std::thread([self, url, cancel, gen]() {
    FetchResult fetched = FetchEnvelopeBlocking(url, cancel, 12'000);
    if (!self)
      return;
    QMetaObject::invokeMethod(
        self.data(),
        [self, gen, fetched = std::move(fetched)]() mutable {
          if (!self)
            return;
          const bool was_manual = self->m_in_flight_manual;
          const QPointer<QWidget> fb = self->m_in_flight_feedback_parent;
          self->OnFetchCompleted(gen, was_manual, std::move(fetched), fb);
        },
        Qt::QueuedConnection);
  }).detach();
}

void HaokeUpdateController::OnFetchCompleted(std::uint64_t gen, bool was_manual,
                                             FetchResult fetch_res,
                                             QPointer<QWidget> feedback_parent)
{
  if (m_disposed || gen != m_generation)
    return;

  m_in_flight = false;
  m_in_flight_manual = false;
  m_in_flight_feedback_parent.clear();
  m_active_cancel.reset();

  if (!was_manual && !CanPromptNow())
    return;

  QWidget* parent = feedback_parent ? feedback_parent.data() : m_owner_window.data();

  if (!fetch_res.ok)
  {
    if (fetch_res.error_code == QStringLiteral("CANCELLED"))
      return;
    if (was_manual)
    {
      ModalMessageBox::warning(parent, HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                               LocalizedErrorSummary(fetch_res.error_code));
    }
    else
    {
      ScheduleForegroundRetry(60'000);
    }
    return;
  }

  StoredState state;
  if (!LoadState(&state))
  {
    if (was_manual)
    {
      ModalMessageBox::warning(parent, HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                               LocalizedErrorSummary(QStringLiteral("INVALID_STORED_STATE")));
    }
    return;
  }

  const std::int64_t now_ms = NowMs();
  const VerificationResult vr =
      VerifyEnvelope(fetch_res.body, m_config, m_device, state.checkpoint, now_ms);
  if (!vr.ok)
  {
    m_active_offer.reset();
    if (was_manual)
    {
      ModalMessageBox::warning(parent, HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                               LocalizedErrorSummary(vr.error_code));
    }
    else
    {
      ScheduleForegroundRetry(60'000);
    }
    return;
  }

  state.checkpoint = vr.next_checkpoint;
  if (!SaveState(state))
  {
    m_active_offer.reset();
    if (was_manual)
    {
      ModalMessageBox::warning(parent, HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                               LocalizedErrorSummary(QStringLiteral("STORAGE_UNAVAILABLE")));
    }
    return;
  }

  m_session_retry_count = 0;

  if (vr.availability != Availability::Available || !vr.release.has_value())
  {
    m_active_offer.reset();
    if (was_manual)
    {
      QString msg;
      if (vr.availability == Availability::Incompatible)
      {
        msg = HaokeWin::Tr("检测到新版本，但与当前 Windows 版本或 CPU 架构不兼容。",
                           "A newer release exists, but it is not compatible with this Windows version or CPU architecture.");
      }
      else
      {
        msg = HaokeWin::Tr("当前已是最新浩科版（%1），签名校验已通过。",
                           "You are already on the latest Haoke Edition (%1). Signature verified.")
                  .arg(QString::fromUtf8(HaokeWin::HAOKE_VERSION_STR));
      }
      ModalMessageBox::information(parent, HaokeWin::Tr("检查浩科版更新", "Check for Haoke Updates"),
                                   msg);
    }
    return;
  }

  if (!was_manual && IsVersionSuppressed(state, vr.release->version_code, now_ms))
    return;

  ActiveOffer offer;
  offer.release = *vr.release;
  offer.expires_at_ms = vr.expires_at_ms;
  offer.generation = m_generation;
  m_active_offer = offer;
  PresentOfferDialog(offer, was_manual, parent);
}

void HaokeUpdateController::PresentOfferDialog(const ActiveOffer& offer, bool manual,
                                               QWidget* parent)
{
  if (m_disposed || offer.generation != m_generation || offer.expires_at_ms <= NowMs())
    return;
  if (!manual && !CanPromptNow())
    return;

  StoredState state;
  if (!LoadState(&state))
    return;
  if (!manual && IsVersionSuppressed(state, offer.release.version_code, NowMs()))
    return;

  // Persist prompted version at the synchronous UI presentation boundary (fail-closed if storage fails).
  const StoredState previous = state;
  state.prompted_version_code = offer.release.version_code;
  state.snoozed_version_code.reset();
  state.snoozed_until_ms = 0;
  if (!SaveState(state))
    return;

  if (m_disposed || offer.generation != m_generation || offer.expires_at_ms <= NowMs() ||
      (!manual && !CanPromptNow()))
  {
    SaveState(previous);
    return;
  }

  QDialog dlg(parent);
  dlg.setWindowTitle(HaokeWin::Tr("发现新版本 · 海豚模拟器浩科优化版",
                                  "New Update Available · Dolphin Haoke Edition"));
  dlg.setMinimumWidth(520);

  auto* root = new QVBoxLayout(&dlg);
  root->setContentsMargins(18, 16, 18, 16);
  root->setSpacing(12);

  auto* header = new QLabel(
      HaokeWin::Tr("发现新版本：%1（安装包约 %2）", "Version %1 is available (%2)")
          .arg(offer.release.version_name, FormatSizeMB(offer.release.artifact.size_bytes)),
      &dlg);
  header->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
  header->setWordWrap(true);
  root->addWidget(header);

  auto* sub = new QLabel(
      HaokeWin::Tr("当前版本：%1 · Ed25519 签名与身份核验已通过",
                   "Current version: %1 · Verified via pinned Ed25519 signature")
          .arg(QString::fromUtf8(HaokeWin::HAOKE_VERSION_STR)),
      &dlg);
  sub->setStyleSheet(QStringLiteral("font-size: 12px; color: #60687C;"));
  root->addWidget(sub);

  auto* notes_box = new QPlainTextEdit(&dlg);
  notes_box->setReadOnly(true);
  notes_box->setMinimumHeight(160);
  const QString notes_text = HaokeWin::IsChineseUI()
                                 ? (offer.release.notes_zh.isEmpty() ? offer.release.notes_en
                                                                     : offer.release.notes_zh)
                                 : (offer.release.notes_en.isEmpty() ? offer.release.notes_zh
                                                                     : offer.release.notes_en);
  notes_box->setPlainText(notes_text);
  root->addWidget(notes_box, 1);

  auto* btn_row = new QHBoxLayout;
  auto* btn_ignore = new QPushButton(HaokeWin::Tr("忽略此版本", "Ignore This Version"), &dlg);
  auto* btn_later = new QPushButton(HaokeWin::Tr("稍后提醒", "Later"), &dlg);
  auto* btn_download =
      new QPushButton(HaokeWin::Tr("前往浩科下载页", "Open Download Page"), &dlg);
  btn_download->setProperty("haokeRole", QStringLiteral("primary"));
  btn_download->setDefault(true);

  connect(btn_ignore, &QPushButton::clicked, &dlg, [this, &dlg, vc = offer.release.version_code] {
    StoredState st;
    if (LoadState(&st))
    {
      st.ignored_version_code = vc;
      SaveState(st);
    }
    m_active_offer.reset();
    dlg.reject();
  });
  connect(btn_later, &QPushButton::clicked, &dlg, [this, &dlg, vc = offer.release.version_code] {
    StoredState st;
    if (LoadState(&st))
    {
      st.snoozed_version_code = vc;
      st.snoozed_until_ms = NowMs() + DAY_MS;
      SaveState(st);
    }
    m_active_offer.reset();
    dlg.reject();
  });
  connect(btn_download, &QPushButton::clicked, &dlg, [this, &dlg, url = offer.release.page_url] {
    // User-clicked external browser navigation only (never auto-downloads or auto-installs).
    if (!QDesktopServices::openUrl(QUrl(url)))
    {
      ModalMessageBox::warning(
          &dlg, HaokeWin::Tr("无法打开浏览器", "Unable to Open Browser"),
          HaokeWin::Tr("未能启动默认浏览器，请手动访问：%1",
                       "Could not launch your browser. Please open: %1")
              .arg(url));
    }
    m_active_offer.reset();
    dlg.accept();
  });

  btn_row->addWidget(btn_ignore);
  btn_row->addStretch(1);
  btn_row->addWidget(btn_later);
  btn_row->addWidget(btn_download);
  root->addLayout(btn_row);

  dlg.exec();
  m_active_offer.reset();
}

}  // namespace HaokeUpdate
