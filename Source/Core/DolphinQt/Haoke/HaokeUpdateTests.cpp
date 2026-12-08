// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>
#include <cstdlib>
#include <memory>

#include "DolphinQt/Haoke/HaokeUpdateVerifier.h"

using namespace HaokeUpdate;

namespace
{
int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const char* name, const QString& detail = {})
{
  if (cond)
  {
    ++g_passed;
    std::printf("  [PASS] %s\n", name);
  }
  else
  {
    ++g_failed;
    std::printf("  [FAIL] %s %s\n", name, detail.toUtf8().constData());
  }
}

QByteArray BuildEnvelopeJson(const QJsonObject& env)
{
  return QJsonDocument(env).toJson(QJsonDocument::Compact);
}
}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);

  QString fixture_path;
  bool run_live = false;
  for (int i = 1; i < argc; ++i)
  {
    const QString arg = QString::fromLocal8Bit(argv[i]);
    if (arg == QStringLiteral("--live"))
      run_live = true;
    else if (fixture_path.isEmpty())
      fixture_path = arg;
  }

  std::printf("=== Haoke Windows v2 Signed Update Tests ===\n");

  // 1. URL & OS version compatibility checks
  {
    const Config prod = GetProductionConfig();
    const QString feed_url = BuildFeedUrl(prod);
    Check(ValidateFeedUrl(feed_url), "production feed URL valid", feed_url);
    Check(!ValidateFeedUrl(QStringLiteral("http://haoke.org/api/client-updates/v2/Windows/a/stable")),
          "reject HTTP feed URL");
    Check(!ValidateFeedUrl(QStringLiteral("https://evil.example/api/client-updates/v2/Windows/a/stable")),
          "reject non-haoke.org host");
    Check(!ValidateFeedUrl(QStringLiteral("https://haoke.org/api/client-updates/v2/Windows/a/stable?x=1")),
          "reject query string in feed URL");
    Check(SupportsOsVersion(QStringLiteral("10.0.22631"), QStringLiteral("10.0.18362")),
          "Windows 11 >= Windows 10 1903");
    Check(SupportsOsVersion(QStringLiteral("10.0.18362"), QStringLiteral("10.0.18362")),
          "exact minOS accepted");
    Check(!SupportsOsVersion(QStringLiteral("10.0.17763"), QStringLiteral("10.0.18362")),
          "older Windows rejected");
  }

  // 2. Server-to-client official fixture interoperability (server-v2.json)
  if (!fixture_path.isEmpty())
  {
    QFile f(fixture_path);
    Check(f.open(QIODevice::ReadOnly), "open server-v2.json fixture", fixture_path);
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const std::int64_t test_now = static_cast<std::int64_t>(root.value(QStringLiteral("testNow")).toDouble());

    Config cfg;
    cfg.software_id = root.value(QStringLiteral("softwareId")).toString();
    cfg.application_id = root.value(QStringLiteral("applicationId")).toString();
    cfg.platform = QStringLiteral("Windows");
    cfg.channel = QStringLiteral("stable");
    const QJsonObject win_id =
        root.value(QStringLiteral("identities")).toObject().value(QStringLiteral("Windows")).toObject();
    cfg.identity.kind = win_id.value(QStringLiteral("kind")).toString();
    cfg.identity.publisher = win_id.value(QStringLiteral("publisher")).toString();
    cfg.identity.certificate_sha256 = win_id.value(QStringLiteral("certificateSha256")).toString();
    cfg.public_keys.insert(root.value(QStringLiteral("keyId")).toString(),
                           root.value(QStringLiteral("publicKeyBase64")).toString());

    Device dev;
    dev.version_code = 5;
    dev.os_version = QStringLiteral("10.0.22631");
    dev.architecture = QStringLiteral("x64");

    QJsonObject env_none, env_pub, env_withdrawn;
    for (const QJsonValue& v : root.value(QStringLiteral("fixtures")).toArray())
    {
      const QJsonObject item = v.toObject();
      if (item.value(QStringLiteral("platform")).toString() != QStringLiteral("Windows"))
        continue;
      const QString phase = item.value(QStringLiteral("phase")).toString();
      if (phase == QStringLiteral("none"))
        env_none = item.value(QStringLiteral("envelope")).toObject();
      else if (phase == QStringLiteral("published"))
        env_pub = item.value(QStringLiteral("envelope")).toObject();
      else if (phase == QStringLiteral("withdrawn"))
        env_withdrawn = item.value(QStringLiteral("envelope")).toObject();
    }

    Check(!env_none.isEmpty() && !env_pub.isEmpty() && !env_withdrawn.isEmpty(),
          "located Windows none/published/withdrawn server fixtures");

    // 2a. Verify none -> published -> withdrawn progression with checkpoint
    const VerificationResult r_none =
        VerifyEnvelope(BuildEnvelopeJson(env_none), cfg, dev, std::nullopt, test_now);
    Check(r_none.ok && r_none.availability == Availability::None && r_none.revision == 0,
          "server fixture Windows none passes Ed25519 verification", r_none.error_code);

    const VerificationResult r_pub =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), cfg, dev, r_none.next_checkpoint, test_now);
    Check(r_pub.ok && r_pub.availability == Availability::Available && r_pub.release.has_value(),
          "server fixture Windows published passes Ed25519 verification", r_pub.error_code);

    // Current version check (device version >= release version)
    Device up_to_date_dev = dev;
    if (r_pub.release.has_value())
      up_to_date_dev.version_code = r_pub.release->version_code;
    const VerificationResult r_cur =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), cfg, up_to_date_dev, r_pub.next_checkpoint, test_now);
    Check(r_cur.ok && r_cur.availability == Availability::Current,
          "same-revision replay with matching digest accepted & marks Current", r_cur.error_code);

    // Incompatible architecture
    Device arm_dev = dev;
    arm_dev.architecture = QStringLiteral("arm64");
    const VerificationResult r_incompat_arch =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), cfg, arm_dev, std::nullopt, test_now);
    Check(r_incompat_arch.ok && r_incompat_arch.availability == Availability::Incompatible,
          "incompatible CPU architecture detected", r_incompat_arch.error_code);

    // Incompatible OS
    Device old_os_dev = dev;
    old_os_dev.os_version = QStringLiteral("6.1.7601");
    const VerificationResult r_incompat_os =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), cfg, old_os_dev, std::nullopt, test_now);
    Check(r_incompat_os.ok && r_incompat_os.availability == Availability::Incompatible,
          "incompatible minOS detected", r_incompat_os.error_code);

    // Withdrawn progression & rollback rejection
    const VerificationResult r_withdrawn = VerifyEnvelope(
        BuildEnvelopeJson(env_withdrawn), cfg, dev, r_pub.next_checkpoint, test_now);
    Check(r_withdrawn.ok && r_withdrawn.availability == Availability::Withdrawn &&
              !r_withdrawn.release.has_value(),
          "server fixture Windows withdrawn clears offer", r_withdrawn.error_code);

    const VerificationResult r_rollback = VerifyEnvelope(
        BuildEnvelopeJson(env_pub), cfg, dev, r_withdrawn.next_checkpoint, test_now);
    Check(!r_rollback.ok && r_rollback.error_code == QStringLiteral("REVISION_ROLLBACK"),
          "replaying older published revision after withdrawal rejected (REVISION_ROLLBACK)",
          r_rollback.error_code);

    // Tampered signature rejection
    QJsonObject tampered_sig = env_pub;
    QString sig_str = tampered_sig.value(QStringLiteral("signature")).toString();
    sig_str[0] = (sig_str[0] == QLatin1Char('A')) ? QLatin1Char('B') : QLatin1Char('A');
    tampered_sig.insert(QStringLiteral("signature"), sig_str);
    const VerificationResult r_tamper_sig =
        VerifyEnvelope(BuildEnvelopeJson(tampered_sig), cfg, dev, std::nullopt, test_now);
    Check(!r_tamper_sig.ok && r_tamper_sig.error_code == QStringLiteral("INVALID_SIGNATURE"),
          "tampered Ed25519 signature rejected", r_tamper_sig.error_code);

    // Untrusted keyId rejection
    QJsonObject bad_key = env_pub;
    bad_key.insert(QStringLiteral("keyId"), QStringLiteral("attacker-key"));
    const VerificationResult r_bad_key =
        VerifyEnvelope(BuildEnvelopeJson(bad_key), cfg, dev, std::nullopt, test_now);
    Check(!r_bad_key.ok && r_bad_key.error_code == QStringLiteral("UNTRUSTED_KEY"),
          "unknown keyId rejected", r_bad_key.error_code);

    // Wrong publisher / cert pinning rejection
    Config wrong_cert_cfg = cfg;
    wrong_cert_cfg.identity.certificate_sha256 =
        QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    const VerificationResult r_wrong_cert =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), wrong_cert_cfg, dev, std::nullopt, test_now);
    Check(!r_wrong_cert.ok && r_wrong_cert.error_code == QStringLiteral("IDENTITY_MISMATCH"),
          "mismatched Authenticode certificate SHA-256 rejected", r_wrong_cert.error_code);

    // Wrong product softwareId rejection (product A cannot accept product B)
    Config other_product_cfg = cfg;
    other_product_cfg.software_id = QStringLiteral("other-product-id");
    const VerificationResult r_other_prod =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), other_product_cfg, dev, std::nullopt, test_now);
    Check(!r_other_prod.ok && r_other_prod.error_code == QStringLiteral("IDENTITY_MISMATCH"),
          "cross-product envelope rejected (product A vs product B)", r_other_prod.error_code);

    // Wrong channel rejection
    Config qa_cfg = cfg;
    qa_cfg.channel = QStringLiteral("qa");
    const VerificationResult r_wrong_chan =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), qa_cfg, dev, std::nullopt, test_now);
    Check(!r_wrong_chan.ok && r_wrong_chan.error_code == QStringLiteral("IDENTITY_MISMATCH"),
          "cross-channel (stable -> qa) envelope rejected", r_wrong_chan.error_code);

    // Expired envelope rejection
    const VerificationResult r_expired =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), cfg, dev, std::nullopt, test_now + 3 * DAY_MS);
    Check(!r_expired.ok && r_expired.error_code == QStringLiteral("EXPIRED_OR_FUTURE"),
          "expired envelope rejected", r_expired.error_code);

    // Same-revision content mutation rejection
    Checkpoint altered_cp = r_pub.next_checkpoint;
    altered_cp.digest =
        QStringLiteral("0000000000000000000000000000000000000000000000000000000000000000");
    const VerificationResult r_mutated =
        VerifyEnvelope(BuildEnvelopeJson(env_pub), cfg, dev, altered_cp, test_now);
    Check(!r_mutated.ok && r_mutated.error_code == QStringLiteral("REVISION_CONTENT_CHANGED"),
          "same-revision content change rejected", r_mutated.error_code);
  }

  // 3. Throttle, acknowledgement, snooze (Later 24h), Ignore & newer version policy tests
  {
    StoredState st;
    const std::int64_t t0 = 1'700'000'000'000LL;
    st.last_check_at_ms = t0;
    std::int64_t retry_after = 0;
    Check(IsAutomaticThrottled(st, t0 + 20'000, &retry_after) && retry_after == 40'000,
          "1-minute debounce throttles automatic check");
    Check(!IsAutomaticThrottled(st, t0 + 60'001), "debounce clears after 60s");

    st.prompted_version_code = 2609002;
    Check(IsVersionSuppressed(st, 2609002, t0), "same version suppressed after presentation");
    Check(!IsVersionSuppressed(st, 2609003, t0), "newer version remains eligible");

    st.snoozed_version_code = 2609002;
    st.snoozed_until_ms = t0 + DAY_MS;
    Check(IsVersionSuppressed(st, 2609002, t0 + DAY_MS - 1000), "Later suppresses within 24h");
    Check(!IsVersionSuppressed(st, 2609002, t0 + DAY_MS + 1000), "Later re-arms after 24h");

    st.ignored_version_code = 2609002;
    Check(IsVersionSuppressed(st, 2609002, t0 + 10 * DAY_MS), "Ignore suppresses indefinitely");
    Check(!IsVersionSuppressed(st, 2609003, t0 + 10 * DAY_MS), "Ignore does not block newer version");
  }

  // 4. Optional live production Windows feed fetch & verify via WinHTTP + pinned key
  if (run_live)
  {
    Config prod = GetProductionConfig();
    prod.channel = QStringLiteral("stable");
    const QString url = BuildFeedUrl(prod);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    const FetchResult fetched = FetchEnvelopeBlocking(url, cancel, 12'000);
    Check(fetched.ok, "live WinHTTP direct HTTPS no-redirect fetch succeeded", fetched.error_code);
    if (fetched.ok)
    {
      const VerificationResult vr = VerifyEnvelope(
          fetched.body, prod, GetCurrentWindowsDevice(), std::nullopt,
          QDateTime::currentMSecsSinceEpoch());
      Check(vr.ok, "live Windows v2 feed Ed25519 signature & identity verified", vr.error_code);
      std::printf("  [LIVE] status=%s revision=%lld availability=%d\n",
                  vr.status.toUtf8().constData(), static_cast<long long>(vr.revision),
                  static_cast<int>(vr.availability));
    }
  }

  std::printf("=== Summary: %d passed, %d failed ===\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
