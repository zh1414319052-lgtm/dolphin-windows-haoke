// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>

#include "DolphinQt/Haoke/HaokeUpdateVerifier.h"

class QTimer;
class QWidget;

namespace HaokeUpdate
{

// Single owner per product binding (owned by MainWindow).
class HaokeUpdateController final : public QObject
{
  Q_OBJECT

public:
  explicit HaokeUpdateController(QWidget* owner_window, QObject* parent = nullptr);
  ~HaokeUpdateController() override;

  // Update foreground / safe-to-prompt eligibility (cancels in-flight checks & retry timers when false).
  void SetLifecycle(bool foreground, bool can_prompt);

  // Quiet foreground check (1-minute debounce; bounded 1m + 5m foreground retries on failure).
  void TriggerAutomaticCheck();

  // Explicit user-triggered check from About / Help menu (bypasses debounce/ignore/snooze, never crypto/identity).
  void CheckManually(QWidget* dialog_parent = nullptr);

  void CancelActiveWork();

private:
  struct ActiveOffer
  {
    Release release;
    std::int64_t expires_at_ms = 0;
    std::uint64_t generation = 0;
  };

  void StartCheck(bool manual, QPointer<QWidget> feedback_parent);
  void OnFetchCompleted(std::uint64_t gen, bool was_manual, FetchResult fetch_res,
                        QPointer<QWidget> feedback_parent);
  void ScheduleForegroundRetry(std::int64_t delay_ms);
  void PresentOfferDialog(const ActiveOffer& offer, bool manual, QWidget* parent);

  bool LoadState(StoredState* out) const;
  bool SaveState(const StoredState& state) const;
  bool CanPromptNow() const;

  QPointer<QWidget> m_owner_window;
  Config m_config;
  Device m_device;
  QString m_scope_key;
  QString m_settings_prefix;

  bool m_foreground = false;
  bool m_can_prompt = false;
  bool m_disposed = false;
  bool m_in_flight = false;
  bool m_in_flight_manual = false;
  QPointer<QWidget> m_in_flight_feedback_parent;
  int m_session_retry_count = 0;
  std::uint64_t m_generation = 0;
  std::shared_ptr<std::atomic<bool>> m_active_cancel;
  std::optional<ActiveOffer> m_active_offer;
  QTimer* m_retry_timer = nullptr;
};

}  // namespace HaokeUpdate
