// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

namespace HaokeUpdate
{

inline constexpr std::int64_t DAY_MS = 86'400'000;
inline constexpr std::int64_t AUTOMATIC_INTERVAL_MS = 60'000;
inline constexpr std::int64_t CLOCK_SKEW_MS = 300'000;
inline constexpr std::int64_t MAX_LIFETIME_MS = 2 * DAY_MS;
inline constexpr int MAX_ENVELOPE_BYTES = 65'536;
inline constexpr int MAX_PAYLOAD_BYTES = 32'768;

struct WindowsIdentity
{
  QString kind = QStringLiteral("authenticode");
  QString publisher;
  QString certificate_sha256;

  bool operator==(const WindowsIdentity& other) const = default;
};

struct Config
{
  QString software_id;
  QString application_id;
  QString platform = QStringLiteral("Windows");
  QString channel = QStringLiteral("stable");
  WindowsIdentity identity;
  QMap<QString, QString> public_keys;  // keyId -> standard padded base64 (32 bytes)
};

struct Device
{
  std::int64_t version_code = 0;
  QString os_version;    // e.g. "10.0.22631"
  QString architecture;  // "x64", "x86", "arm64"
};

struct Checkpoint
{
  std::int64_t revision = 0;
  QString digest;  // lowercase 64-char sha256 hex of canonical business payload
  std::int64_t max_version_code = 0;
};

struct Artifact
{
  QString distribution;  // "direct"
  QString sha256;
  std::int64_t size_bytes = 0;
  QString min_os;
  QStringList architectures;
  QString action_url;
};

struct Release
{
  QString release_id;
  QString software_id;
  std::int64_t version_code = 0;
  QString version_name;
  QString published_at;
  QString notes_zh;
  QString notes_en;
  QString page_url;
  Artifact artifact;
};

enum class Availability
{
  None,
  Withdrawn,
  Current,
  Incompatible,
  Available,
};

struct VerificationResult
{
  bool ok = false;
  QString error_code;
  Availability availability = Availability::None;
  std::int64_t revision = 0;
  QString status;
  std::int64_t issued_at_ms = 0;
  std::int64_t expires_at_ms = 0;
  std::optional<Release> release;
  Checkpoint next_checkpoint;
};

struct StoredState
{
  QString scope;
  std::optional<Checkpoint> checkpoint;
  std::optional<std::int64_t> last_check_at_ms;
  std::optional<std::int64_t> ignored_version_code;
  std::optional<std::int64_t> prompted_version_code;
  std::optional<std::int64_t> snoozed_version_code;
  std::int64_t snoozed_until_ms = 0;
};

QString BuildFeedUrl(const Config& config);
QString BuildReleasePageUrl(const Config& config, const QString& release_id);
QString BuildReleaseActionUrl(const Config& config, const QString& release_id);
QString BuildScopeKey(const Config& config);
QString BuildScopeHash(const Config& config);
bool ValidateFeedUrl(const QString& url);
bool SupportsOsVersion(const QString& actual, const QString& minimum);

// Full v2 Ed25519 envelope verification over exact decoded payload bytes.
VerificationResult VerifyEnvelope(const QByteArray& envelope_utf8, const Config& config,
                                  const Device& device,
                                  const std::optional<Checkpoint>& checkpoint,
                                  std::int64_t now_ms);

// Reminder suppression & throttle decision (matches haoke-updates.mjs policy).
bool IsAutomaticThrottled(const StoredState& state, std::int64_t now_ms,
                          std::int64_t* retry_after_ms = nullptr);
bool IsVersionSuppressed(const StoredState& state, std::int64_t version_code,
                         std::int64_t now_ms);

// Production Windows configuration helper (public metadata & pinned Ed25519 public key only).
Config GetProductionConfig();
Device GetCurrentWindowsDevice();

struct FetchResult
{
  bool ok = false;
  QString error_code;
  QByteArray body;
};

// Direct HTTPS-only, zero-redirect, no-cookie/no-credential WinHTTP transport.
FetchResult FetchEnvelopeBlocking(const QString& url,
                                  const std::shared_ptr<std::atomic<bool>>& cancel_flag,
                                  int timeout_ms = 12'000);

}  // namespace HaokeUpdate
