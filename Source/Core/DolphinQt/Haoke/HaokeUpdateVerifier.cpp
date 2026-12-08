// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeUpdateVerifier.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#include <winhttp.h>
#endif

extern "C" {
#include "ed25519.h"
}

#include "DolphinQt/Haoke/HaokeWindows.h"

namespace HaokeUpdate
{
namespace
{

bool IsValidStrictUtf8(const QByteArray& bytes)
{
  const auto* data = reinterpret_cast<const unsigned char*>(bytes.constData());
  const int len = bytes.size();
  int i = 0;
  while (i < len)
  {
    const unsigned char c = data[i];
    if (c <= 0x7F)
    {
      i += 1;
    }
    else if (c >= 0xC2 && c <= 0xDF)
    {
      if (i + 1 >= len || (data[i + 1] & 0xC0) != 0x80)
        return false;
      i += 2;
    }
    else if (c >= 0xE0 && c <= 0xEF)
    {
      if (i + 2 >= len)
        return false;
      const unsigned char c1 = data[i + 1];
      const unsigned char c2 = data[i + 2];
      if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80)
        return false;
      if (c == 0xE0 && c1 < 0xA0)
        return false;
      if (c == 0xED && c1 >= 0xA0)
        return false;  // UTF-16 surrogates forbidden
      i += 3;
    }
    else if (c >= 0xF0 && c <= 0xF4)
    {
      if (i + 3 >= len)
        return false;
      const unsigned char c1 = data[i + 1];
      const unsigned char c2 = data[i + 2];
      const unsigned char c3 = data[i + 3];
      if ((c1 & 0xC0) != 0x80 || (c2 & 0xC0) != 0x80 || (c3 & 0xC0) != 0x80)
        return false;
      if (c == 0xF0 && c1 < 0x90)
        return false;
      if (c == 0xF4 && c1 >= 0x90)
        return false;
      i += 4;
    }
    else
    {
      return false;
    }
  }
  return true;
}

bool MatchesRegex(const QString& value, const char* pattern)
{
  const QRegularExpression re(QString::fromLatin1(pattern));
  return re.match(value).hasMatch();
}

bool IsValidId(const QString& value)
{
  return MatchesRegex(value, "^[A-Za-z0-9][A-Za-z0-9_-]{0,79}$");
}

bool IsValidWindowsAppId(const QString& value)
{
  return value.size() <= 128 && MatchesRegex(value, "^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$");
}

bool IsValidHex64(const QString& value)
{
  return MatchesRegex(value, "^[a-f0-9]{64}$");
}

bool IsValidPlainText(const QString& value, int max_len = 4000)
{
  if (value.size() > max_len)
    return false;
  for (const QChar ch : value)
  {
    const ushort u = ch.unicode();
    if (u <= 0x08 || u == 0x0B || u == 0x0C || (u >= 0x0E && u <= 0x1F) || u == 0x7F ||
        u == '<' || u == '>')
    {
      return false;
    }
  }
  return true;
}

bool HasExactKeys(const QJsonObject& obj, const QStringList& expected)
{
  if (obj.size() != expected.size())
    return false;
  for (const QString& key : expected)
  {
    if (!obj.contains(key))
      return false;
  }
  return true;
}

bool ReadSafeInt64(const QJsonValue& val, std::int64_t min_val, std::int64_t* out)
{
  if (!val.isDouble())
    return false;
  const double d = val.toDouble();
  if (!std::isfinite(d) || std::floor(d) != d)
    return false;
  constexpr double MAX_SAFE_INT = 9007199254740991.0;
  if (d < static_cast<double>(min_val) || d > MAX_SAFE_INT)
    return false;
  *out = static_cast<std::int64_t>(d);
  return true;
}

bool DecodeStrictBase64(const QString& b64, int exact_len, int max_len, QByteArray* out)
{
  const int max_chars = ((max_len + 2) / 3) * 4;
  if (b64.size() > max_chars)
    return false;
  if (!MatchesRegex(b64, "^(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?$"))
    return false;
  const QByteArray decoded =
      QByteArray::fromBase64(b64.toLatin1(), QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
  if (decoded.size() > max_len)
    return false;
  if (exact_len > 0 && decoded.size() != exact_len)
    return false;
  if (QString::fromLatin1(decoded.toBase64(QByteArray::Base64Encoding)) != b64)
    return false;
  *out = decoded;
  return true;
}

bool ParseStrictUtcIsoMs(const QString& iso, std::int64_t* out_ms)
{
  if (!MatchesRegex(iso, "^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}\\.\\d{3}Z$"))
    return false;
  const QDateTime dt = QDateTime::fromString(iso, Qt::ISODateWithMs);
  if (!dt.isValid())
    return false;
  const QDateTime utc = dt.toUTC();
  if (utc.toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss.zzz'Z'")) != iso)
    return false;
  *out_ms = utc.toMSecsSinceEpoch();
  return true;
}

bool ParseOsVersionParts(const QString& version, std::vector<int>* parts)
{
  if (!MatchesRegex(version, "^\\d{1,5}(?:\\.\\d{1,5}){0,3}$"))
    return false;
  const QStringList split = version.split(QLatin1Char('.'));
  parts->clear();
  parts->reserve(static_cast<std::size_t>(split.size()));
  for (const QString& seg : split)
  {
    bool ok = false;
    const int n = seg.toInt(&ok);
    if (!ok || n < 0)
      return false;
    parts->push_back(n);
  }
  return !parts->empty();
}

QByteArray JsonEscapeString(const QString& s)
{
  QByteArray out;
  out.reserve(s.size() + 8);
  out.append('"');
  const QByteArray utf8 = s.toUtf8();
  for (int i = 0; i < utf8.size(); ++i)
  {
    const unsigned char c = static_cast<unsigned char>(utf8[i]);
    switch (c)
    {
    case '"':
      out.append("\\\"");
      break;
    case '\\':
      out.append("\\\\");
      break;
    case '\b':
      out.append("\\b");
      break;
    case '\f':
      out.append("\\f");
      break;
    case '\n':
      out.append("\\n");
      break;
    case '\r':
      out.append("\\r");
      break;
    case '\t':
      out.append("\\t");
      break;
    default:
      if (c < 0x20)
      {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
        out.append(buf);
      }
      else
      {
        out.append(static_cast<char>(c));
      }
      break;
    }
  }
  out.append('"');
  return out;
}

// Deterministic canonical JSON serialization matching haoke-updates.mjs:canonical()
QByteArray CanonicalizeJson(const QJsonValue& val)
{
  if (val.isNull() || val.isUndefined())
    return QByteArrayLiteral("null");
  if (val.isBool())
    return val.toBool() ? QByteArrayLiteral("true") : QByteArrayLiteral("false");
  if (val.isDouble())
  {
    const double d = val.toDouble();
    constexpr double MAX_SAFE_INT = 9007199254740991.0;
    if (std::isfinite(d) && std::floor(d) == d && d >= -MAX_SAFE_INT && d <= MAX_SAFE_INT)
      return QByteArray::number(static_cast<qlonglong>(d));
    return QByteArray::number(d, 'g', 17);
  }
  if (val.isString())
    return JsonEscapeString(val.toString());
  if (val.isArray())
  {
    const QJsonArray arr = val.toArray();
    QByteArray out;
    out.append('[');
    for (int i = 0; i < arr.size(); ++i)
    {
      if (i > 0)
        out.append(',');
      out.append(CanonicalizeJson(arr.at(i)));
    }
    out.append(']');
    return out;
  }
  if (val.isObject())
  {
    const QJsonObject obj = val.toObject();
    QStringList keys = obj.keys();
    std::sort(keys.begin(), keys.end());
    QByteArray out;
    out.append('{');
    for (int i = 0; i < keys.size(); ++i)
    {
      if (i > 0)
        out.append(',');
      out.append(JsonEscapeString(keys.at(i)));
      out.append(':');
      out.append(CanonicalizeJson(obj.value(keys.at(i))));
    }
    out.append('}');
    return out;
  }
  return QByteArrayLiteral("null");
}

QJsonObject IdentityToJson(const WindowsIdentity& id)
{
  QJsonObject obj;
  obj.insert(QStringLiteral("kind"), id.kind);
  obj.insert(QStringLiteral("publisher"), id.publisher);
  obj.insert(QStringLiteral("certificateSha256"), id.certificate_sha256);
  return obj;
}

bool ValidateConfigAndDevice(const Config& config, const Device& device, QString* error_code)
{
  if (!IsValidId(config.software_id) || config.platform != QStringLiteral("Windows") ||
      !IsValidWindowsAppId(config.application_id) ||
      (config.channel != QStringLiteral("stable") && config.channel != QStringLiteral("qa")))
  {
    *error_code = QStringLiteral("INVALID_CONFIGURATION");
    return false;
  }
  if (config.identity.kind != QStringLiteral("authenticode") ||
      !IsValidPlainText(config.identity.publisher, 500) ||
      config.identity.publisher.trimmed().isEmpty() ||
      !IsValidHex64(config.identity.certificate_sha256))
  {
    *error_code = QStringLiteral("INVALID_IDENTITY");
    return false;
  }
  if (config.public_keys.isEmpty())
  {
    *error_code = QStringLiteral("MISSING_PIN");
    return false;
  }
  for (auto it = config.public_keys.cbegin(); it != config.public_keys.cend(); ++it)
  {
    QByteArray key_bytes;
    if (!DecodeStrictBase64(it.value(), 32, 32, &key_bytes))
    {
      *error_code = QStringLiteral("INVALID_BASE64");
      return false;
    }
  }
  const QStringList allowed_arches = {QStringLiteral("x86"), QStringLiteral("x64"),
                                      QStringLiteral("arm64")};
  std::vector<int> os_parts;
  if (device.version_code < 0 || !allowed_arches.contains(device.architecture) ||
      !ParseOsVersionParts(device.os_version, &os_parts))
  {
    *error_code = QStringLiteral("INVALID_DEVICE");
    return false;
  }
  return true;
}

QString PercentEncodeSegment(const QString& seg)
{
  return QString::fromLatin1(QUrl::toPercentEncoding(seg));
}

VerificationResult Fail(const char* code)
{
  VerificationResult r;
  r.ok = false;
  r.error_code = QString::fromLatin1(code);
  return r;
}

}  // namespace

QString BuildFeedUrl(const Config& config)
{
  return QStringLiteral("https://haoke.org/api/client-updates/v2/%1/%2/%3")
      .arg(config.platform, PercentEncodeSegment(config.application_id), config.channel);
}

QString BuildReleasePageUrl(const Config& config, const QString& release_id)
{
  return QStringLiteral("https://haoke.org/software/%1/releases/v2/%2/%3/%4")
      .arg(PercentEncodeSegment(config.software_id), PercentEncodeSegment(config.platform),
           PercentEncodeSegment(config.channel), PercentEncodeSegment(release_id));
}

QString BuildReleaseActionUrl(const Config& config, const QString& release_id)
{
  return QStringLiteral("https://haoke.org/api/client-updates/v2/releases/%1/%2/%3/%4/download")
      .arg(PercentEncodeSegment(config.software_id), PercentEncodeSegment(config.platform),
           PercentEncodeSegment(config.channel), PercentEncodeSegment(release_id));
}

QString BuildScopeKey(const Config& config)
{
  QJsonObject scope_obj;
  scope_obj.insert(QStringLiteral("softwareId"), config.software_id);
  scope_obj.insert(QStringLiteral("applicationId"), config.application_id);
  scope_obj.insert(QStringLiteral("platform"), config.platform);
  scope_obj.insert(QStringLiteral("channel"), config.channel);
  scope_obj.insert(QStringLiteral("identity"), IdentityToJson(config.identity));
  return QStringLiteral("haoke-updates:v2:") + QString::fromUtf8(CanonicalizeJson(scope_obj));
}

QString BuildScopeHash(const Config& config)
{
  const QByteArray hash =
      QCryptographicHash::hash(BuildScopeKey(config).toUtf8(), QCryptographicHash::Sha256);
  return QString::fromLatin1(hash.toHex().left(24));
}

bool ValidateFeedUrl(const QString& url_str)
{
  const QUrl url(url_str, QUrl::StrictMode);
  if (!url.isValid())
    return false;
  if (url.scheme() != QStringLiteral("https"))
    return false;
  if (url.host() != QStringLiteral("haoke.org"))
    return false;
  if (url.port() != -1 || !url.userName().isEmpty() || !url.password().isEmpty())
    return false;
  if (url.hasQuery() || url.hasFragment())
    return false;
  return url.path().startsWith(QStringLiteral("/api/client-updates/v2/"));
}

bool SupportsOsVersion(const QString& actual, const QString& minimum)
{
  std::vector<int> a;
  std::vector<int> b;
  if (!ParseOsVersionParts(actual, &a) || !ParseOsVersionParts(minimum, &b))
    return false;
  const std::size_t n = std::max(a.size(), b.size());
  for (std::size_t i = 0; i < n; ++i)
  {
    const int av = i < a.size() ? a[i] : 0;
    const int bv = i < b.size() ? b[i] : 0;
    if (av != bv)
      return av > bv;
  }
  return true;
}

VerificationResult VerifyEnvelope(const QByteArray& envelope_utf8, const Config& config,
                                  const Device& device,
                                  const std::optional<Checkpoint>& checkpoint,
                                  std::int64_t now_ms)
{
  QString cfg_err;
  if (!ValidateConfigAndDevice(config, device, &cfg_err))
  {
    VerificationResult r;
    r.ok = false;
    r.error_code = cfg_err;
    return r;
  }

  if (envelope_utf8.isEmpty() || envelope_utf8.size() > MAX_ENVELOPE_BYTES ||
      !IsValidStrictUtf8(envelope_utf8))
  {
    return Fail("INVALID_ENVELOPE");
  }

  QJsonParseError env_parse_err{};
  const QJsonDocument env_doc = QJsonDocument::fromJson(envelope_utf8, &env_parse_err);
  if (env_parse_err.error != QJsonParseError::NoError || !env_doc.isObject())
    return Fail("INVALID_ENVELOPE");

  const QJsonObject env = env_doc.object();
  if (!HasExactKeys(env, {QStringLiteral("algorithm"), QStringLiteral("keyId"),
                          QStringLiteral("payload"), QStringLiteral("signature")}))
  {
    return Fail("INVALID_FIELDS");
  }

  const QString algorithm = env.value(QStringLiteral("algorithm")).toString();
  const QString key_id = env.value(QStringLiteral("keyId")).toString();
  if (algorithm != QStringLiteral("Ed25519") || !config.public_keys.contains(key_id))
    return Fail("UNTRUSTED_KEY");

  if (!env.value(QStringLiteral("payload")).isString() ||
      !env.value(QStringLiteral("signature")).isString())
  {
    return Fail("INVALID_BASE64");
  }

  QByteArray payload_bytes;
  QByteArray sig_bytes;
  QByteArray pubkey_bytes;
  if (!DecodeStrictBase64(env.value(QStringLiteral("payload")).toString(), 0, MAX_PAYLOAD_BYTES,
                          &payload_bytes) ||
      !DecodeStrictBase64(env.value(QStringLiteral("signature")).toString(), 64, 64, &sig_bytes) ||
      !DecodeStrictBase64(config.public_keys.value(key_id), 32, 32, &pubkey_bytes))
  {
    return Fail("INVALID_BASE64");
  }

  // Verify Ed25519 signature over the EXACT decoded payload bytes BEFORE parsing JSON.
  const int sig_ok =
      ed25519_verify(reinterpret_cast<const unsigned char*>(sig_bytes.constData()),
                     reinterpret_cast<const unsigned char*>(payload_bytes.constData()),
                     static_cast<std::size_t>(payload_bytes.size()),
                     reinterpret_cast<const unsigned char*>(pubkey_bytes.constData()));
  if (sig_ok != 1)
    return Fail("INVALID_SIGNATURE");

  if (!IsValidStrictUtf8(payload_bytes))
    return Fail("INVALID_PAYLOAD");

  QJsonParseError payload_parse_err{};
  const QJsonDocument payload_doc = QJsonDocument::fromJson(payload_bytes, &payload_parse_err);
  if (payload_parse_err.error != QJsonParseError::NoError || !payload_doc.isObject())
    return Fail("INVALID_PAYLOAD");

  const QJsonObject payload = payload_doc.object();
  if (!HasExactKeys(
          payload, {QStringLiteral("schemaVersion"), QStringLiteral("platform"),
                    QStringLiteral("softwareId"), QStringLiteral("applicationId"),
                    QStringLiteral("channel"), QStringLiteral("identity"),
                    QStringLiteral("revision"), QStringLiteral("issuedAt"),
                    QStringLiteral("expiresAt"), QStringLiteral("status"),
                    QStringLiteral("release")}))
  {
    return Fail("INVALID_FIELDS");
  }

  std::int64_t schema_version = 0;
  if (!ReadSafeInt64(payload.value(QStringLiteral("schemaVersion")), 1, &schema_version) ||
      schema_version != 2)
  {
    return Fail("UNKNOWN_SCHEMA");
  }

  if (payload.value(QStringLiteral("platform")).toString() != config.platform ||
      payload.value(QStringLiteral("softwareId")).toString() != config.software_id ||
      payload.value(QStringLiteral("applicationId")).toString() != config.application_id ||
      payload.value(QStringLiteral("channel")).toString() != config.channel)
  {
    return Fail("IDENTITY_MISMATCH");
  }

  const QJsonValue id_val = payload.value(QStringLiteral("identity"));
  if (!id_val.isObject())
    return Fail("INVALID_IDENTITY");
  const QJsonObject id_obj = id_val.toObject();
  if (!HasExactKeys(id_obj, {QStringLiteral("kind"), QStringLiteral("publisher"),
                             QStringLiteral("certificateSha256")}))
  {
    return Fail("INVALID_IDENTITY");
  }
  if (id_obj.value(QStringLiteral("kind")).toString() != QStringLiteral("authenticode") ||
      !IsValidPlainText(id_obj.value(QStringLiteral("publisher")).toString(), 500) ||
      id_obj.value(QStringLiteral("publisher")).toString().trimmed().isEmpty() ||
      !IsValidHex64(id_obj.value(QStringLiteral("certificateSha256")).toString()))
  {
    return Fail("INVALID_IDENTITY");
  }
  if (CanonicalizeJson(id_obj) != CanonicalizeJson(IdentityToJson(config.identity)))
    return Fail("IDENTITY_MISMATCH");

  std::int64_t revision = -1;
  const QString status = payload.value(QStringLiteral("status")).toString();
  if (!ReadSafeInt64(payload.value(QStringLiteral("revision")), 0, &revision) ||
      (status != QStringLiteral("none") && status != QStringLiteral("published") &&
       status != QStringLiteral("withdrawn")))
  {
    return Fail("INVALID_STATE");
  }

  std::int64_t issued_ms = 0;
  std::int64_t expires_ms = 0;
  if (!payload.value(QStringLiteral("issuedAt")).isString() ||
      !payload.value(QStringLiteral("expiresAt")).isString() ||
      !ParseStrictUtcIsoMs(payload.value(QStringLiteral("issuedAt")).toString(), &issued_ms) ||
      !ParseStrictUtcIsoMs(payload.value(QStringLiteral("expiresAt")).toString(), &expires_ms))
  {
    return Fail("INVALID_TIME");
  }

  if (issued_ms > now_ms + CLOCK_SKEW_MS || expires_ms <= now_ms || expires_ms <= issued_ms ||
      (expires_ms - issued_ms) > MAX_LIFETIME_MS)
  {
    return Fail("EXPIRED_OR_FUTURE");
  }

  Availability availability = Availability::None;
  std::optional<Release> parsed_release;
  const QJsonValue rel_val = payload.value(QStringLiteral("release"));

  if (status != QStringLiteral("published"))
  {
    if (!rel_val.isNull())
      return Fail("INVALID_STATE");
    if (status == QStringLiteral("none") && revision != 0)
      return Fail("INVALID_STATE");
    if (status == QStringLiteral("withdrawn") && revision <= 0)
      return Fail("INVALID_STATE");
    availability =
        (status == QStringLiteral("withdrawn")) ? Availability::Withdrawn : Availability::None;
  }
  else
  {
    if (revision <= 0 || !rel_val.isObject())
      return Fail("INVALID_STATE");
    const QJsonObject rel = rel_val.toObject();
    if (!HasExactKeys(rel, {QStringLiteral("releaseId"), QStringLiteral("softwareId"),
                            QStringLiteral("versionCode"), QStringLiteral("versionName"),
                            QStringLiteral("publishedAt"), QStringLiteral("notes"),
                            QStringLiteral("pageUrl"), QStringLiteral("artifact")}))
    {
      return Fail("INVALID_FIELDS");
    }

    Release out_rel;
    out_rel.release_id = rel.value(QStringLiteral("releaseId")).toString();
    out_rel.software_id = rel.value(QStringLiteral("softwareId")).toString();
    out_rel.version_name = rel.value(QStringLiteral("versionName")).toString();
    if (!IsValidId(out_rel.release_id) || out_rel.software_id != config.software_id ||
        !ReadSafeInt64(rel.value(QStringLiteral("versionCode")), 1, &out_rel.version_code) ||
        !IsValidPlainText(out_rel.version_name, 80) || out_rel.version_name.trimmed().isEmpty())
    {
      return Fail("INVALID_RELEASE");
    }

    std::int64_t published_ms = 0;
    out_rel.published_at = rel.value(QStringLiteral("publishedAt")).toString();
    if (!rel.value(QStringLiteral("publishedAt")).isString() ||
        !ParseStrictUtcIsoMs(out_rel.published_at, &published_ms) ||
        published_ms > issued_ms + CLOCK_SKEW_MS)
    {
      return Fail("INVALID_TIME");
    }

    const QJsonValue notes_val = rel.value(QStringLiteral("notes"));
    if (!notes_val.isObject())
      return Fail("INVALID_NOTES");
    const QJsonObject notes = notes_val.toObject();
    if (!HasExactKeys(notes, {QStringLiteral("zh"), QStringLiteral("en")}) ||
        !notes.value(QStringLiteral("zh")).isString() ||
        !notes.value(QStringLiteral("en")).isString())
    {
      return Fail("INVALID_NOTES");
    }
    out_rel.notes_zh = notes.value(QStringLiteral("zh")).toString();
    out_rel.notes_en = notes.value(QStringLiteral("en")).toString();
    if (!IsValidPlainText(out_rel.notes_zh) || !IsValidPlainText(out_rel.notes_en))
      return Fail("INVALID_NOTES");

    const QJsonValue art_val = rel.value(QStringLiteral("artifact"));
    if (!art_val.isObject())
      return Fail("INVALID_ARTIFACT");
    const QJsonObject art = art_val.toObject();
    if (!HasExactKeys(art, {QStringLiteral("distribution"), QStringLiteral("sha256"),
                            QStringLiteral("sizeBytes"), QStringLiteral("minOS"),
                            QStringLiteral("architectures"), QStringLiteral("actionUrl")}))
    {
      return Fail("INVALID_FIELDS");
    }

    out_rel.page_url = rel.value(QStringLiteral("pageUrl")).toString();
    out_rel.artifact.action_url = art.value(QStringLiteral("actionUrl")).toString();
    if (out_rel.page_url != BuildReleasePageUrl(config, out_rel.release_id) ||
        out_rel.artifact.action_url != BuildReleaseActionUrl(config, out_rel.release_id))
    {
      return Fail("UNTRUSTED_URL");
    }

    out_rel.artifact.distribution = art.value(QStringLiteral("distribution")).toString();
    if (out_rel.artifact.distribution != QStringLiteral("direct"))
      return Fail("DISTRIBUTION_MISMATCH");

    out_rel.artifact.sha256 = art.value(QStringLiteral("sha256")).toString();
    if (!IsValidHex64(out_rel.artifact.sha256) ||
        !ReadSafeInt64(art.value(QStringLiteral("sizeBytes")), 1, &out_rel.artifact.size_bytes))
    {
      return Fail("INVALID_ARTIFACT");
    }

    out_rel.artifact.min_os = art.value(QStringLiteral("minOS")).toString();
    std::vector<int> min_os_parts;
    if (!art.value(QStringLiteral("minOS")).isString() ||
        !ParseOsVersionParts(out_rel.artifact.min_os, &min_os_parts))
    {
      return Fail("INVALID_OS_VERSION");
    }

    const QJsonValue arches_val = art.value(QStringLiteral("architectures"));
    if (!arches_val.isArray())
      return Fail("INVALID_ARCHITECTURE");
    const QJsonArray arches_arr = arches_val.toArray();
    if (arches_arr.isEmpty())
      return Fail("INVALID_ARCHITECTURE");
    const QStringList allowed_arches = {QStringLiteral("x86"), QStringLiteral("x64"),
                                        QStringLiteral("arm64")};
    QSet<QString> seen;
    for (const QJsonValue& item : arches_arr)
    {
      if (!item.isString())
        return Fail("INVALID_ARCHITECTURE");
      const QString arch = item.toString();
      if (!allowed_arches.contains(arch) || seen.contains(arch))
        return Fail("INVALID_ARCHITECTURE");
      seen.insert(arch);
      out_rel.artifact.architectures.append(arch);
    }

    if (out_rel.version_code <= device.version_code)
    {
      availability = Availability::Current;
    }
    else if (!out_rel.artifact.architectures.contains(device.architecture) ||
             !SupportsOsVersion(device.os_version, out_rel.artifact.min_os))
    {
      availability = Availability::Incompatible;
    }
    else
    {
      availability = Availability::Available;
    }
    parsed_release = std::move(out_rel);
  }

  // Canonical business digest excluding issuedAt & expiresAt (allows hourly server renewal).
  QJsonObject business = payload;
  business.remove(QStringLiteral("issuedAt"));
  business.remove(QStringLiteral("expiresAt"));
  const QByteArray canonical_business = CanonicalizeJson(business);
  const QString digest = QString::fromLatin1(
      QCryptographicHash::hash(canonical_business, QCryptographicHash::Sha256).toHex());

  Checkpoint next_cp;
  next_cp.revision = revision;
  next_cp.digest = digest;
  const std::int64_t rel_vc = parsed_release ? parsed_release->version_code : 0;

  if (checkpoint.has_value())
  {
    if (checkpoint->revision < 0 || !IsValidHex64(checkpoint->digest) ||
        checkpoint->max_version_code < 0)
    {
      return Fail("INVALID_CHECKPOINT");
    }
    if (revision < checkpoint->revision)
      return Fail("REVISION_ROLLBACK");
    if (revision == checkpoint->revision && digest != checkpoint->digest)
      return Fail("REVISION_CONTENT_CHANGED");
    if (parsed_release && parsed_release->version_code < checkpoint->max_version_code)
      return Fail("VERSION_ROLLBACK");
    next_cp.max_version_code = std::max(checkpoint->max_version_code, rel_vc);
  }
  else
  {
    next_cp.max_version_code = rel_vc;
  }

  VerificationResult result;
  result.ok = true;
  result.availability = availability;
  result.revision = revision;
  result.status = status;
  result.issued_at_ms = issued_ms;
  result.expires_at_ms = expires_ms;
  result.release = std::move(parsed_release);
  result.next_checkpoint = std::move(next_cp);
  return result;
}

bool IsAutomaticThrottled(const StoredState& state, std::int64_t now_ms,
                          std::int64_t* retry_after_ms)
{
  if (!state.last_check_at_ms.has_value())
    return false;
  const std::int64_t elapsed = now_ms - *state.last_check_at_ms;
  if (elapsed >= 0 && elapsed < AUTOMATIC_INTERVAL_MS)
  {
    if (retry_after_ms)
      *retry_after_ms = AUTOMATIC_INTERVAL_MS - elapsed;
    return true;
  }
  return false;
}

bool IsVersionSuppressed(const StoredState& state, std::int64_t version_code, std::int64_t now_ms)
{
  if (state.ignored_version_code.has_value() && *state.ignored_version_code == version_code)
    return true;
  if (!state.snoozed_version_code.has_value() || *state.snoozed_version_code == version_code)
  {
    if (state.snoozed_until_ms > now_ms)
      return true;
    if (state.snoozed_version_code.has_value() && *state.snoozed_version_code == version_code &&
        state.snoozed_until_ms > 0)
    {
      return false;
    }
  }
  return state.prompted_version_code.has_value() && *state.prompted_version_code == version_code;
}

Config GetProductionConfig()
{
  Config cfg;
  cfg.software_id = QStringLiteral("bb2c161d7f24a99c");
  cfg.application_id = QStringLiteral("org.dolphinemu.dolphinemu.haoke");
  cfg.platform = QStringLiteral("Windows");
  cfg.channel = HaokeWin::IS_QA_BUILD ? QStringLiteral("qa") : QStringLiteral("stable");
  cfg.identity.kind = QStringLiteral("authenticode");
  cfg.identity.publisher = QStringLiteral("CN=Haoke Tools (Dolphin Emulator Optimized)");
  cfg.identity.certificate_sha256 =
      QStringLiteral("e18d24158661fce7b2dab6ec2d5c267e73dd08d3734ad01d8463420ca2a190fb");
  // Pinned Haoke Tools Ed25519 public notification verification key (public key only).
  cfg.public_keys.insert(QStringLiteral("haoke-updates-000ef7a45a5a58d5"),
                         QStringLiteral("+8cSV1C+t+6GipgPi3a2zjZ4T3W/Z+tZDKzzO4tQXOY="));
  return cfg;
}

Device GetCurrentWindowsDevice()
{
  Device dev;
  dev.version_code = HaokeWin::HAOKE_WIN_VERSION_CODE;
#if defined(_M_ARM64) || defined(__aarch64__)
  dev.architecture = QStringLiteral("arm64");
#elif defined(_M_X64) || defined(__x86_64__)
  dev.architecture = QStringLiteral("x64");
#else
  dev.architecture = QStringLiteral("x86");
#endif
  dev.os_version = QStringLiteral("10.0.18362");

#ifdef _WIN32
  using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
  if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
  {
    auto rtl_get_version =
        reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (rtl_get_version)
    {
      RTL_OSVERSIONINFOW info{};
      info.dwOSVersionInfoSize = sizeof(info);
      if (rtl_get_version(&info) == 0 && info.dwMajorVersion > 0)
      {
        dev.os_version = QStringLiteral("%1.%2.%3")
                             .arg(info.dwMajorVersion)
                             .arg(info.dwMinorVersion)
                             .arg(info.dwBuildNumber);
      }
    }
  }
#endif
  return dev;
}

FetchResult FetchEnvelopeBlocking(const QString& url_str,
                                  const std::shared_ptr<std::atomic<bool>>& cancel_flag,
                                  int timeout_ms)
{
  FetchResult res;
  if (!ValidateFeedUrl(url_str) || timeout_ms <= 0 || timeout_ms > 12'000)
  {
    res.error_code = QStringLiteral("UNTRUSTED_URL");
    return res;
  }
  if (cancel_flag && cancel_flag->load(std::memory_order_relaxed))
  {
    res.error_code = QStringLiteral("CANCELLED");
    return res;
  }

#ifdef _WIN32
  const QUrl qurl(url_str, QUrl::StrictMode);
  const std::wstring host = qurl.host().toStdWString();
  const std::wstring path = qurl.path().toStdWString();

  HINTERNET session = WinHttpOpen(L"Haoke-Dolphin-Updater/2.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session)
  {
    res.error_code = QStringLiteral("NETWORK_ERROR");
    return res;
  }

  auto close_handle = [](HINTERNET& h) {
    if (h)
    {
      WinHttpCloseHandle(h);
      h = nullptr;
    }
  };

  WinHttpSetTimeouts(session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
  DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy,
                   sizeof(redirect_policy));

  HINTERNET connect = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
  if (!connect)
  {
    close_handle(session);
    res.error_code = QStringLiteral("NETWORK_ERROR");
    return res;
  }

  const wchar_t* accept_types[] = {L"application/json", nullptr};
  HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr,
                                         WINHTTP_NO_REFERER, accept_types,
                                         WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
  if (!request)
  {
    close_handle(connect);
    close_handle(session);
    res.error_code = QStringLiteral("NETWORK_ERROR");
    return res;
  }

  WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy,
                   sizeof(redirect_policy));
  DWORD disable_flags = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
  WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disable_flags, sizeof(disable_flags));

  if (cancel_flag && cancel_flag->load(std::memory_order_relaxed))
  {
    close_handle(request);
    close_handle(connect);
    close_handle(session);
    res.error_code = QStringLiteral("CANCELLED");
    return res;
  }

  const BOOL sent = WinHttpSendRequest(request, L"Cache-Control: no-store\r\n",
                                       static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
  if (!sent || !WinHttpReceiveResponse(request, nullptr))
  {
    const DWORD err = GetLastError();
    close_handle(request);
    close_handle(connect);
    close_handle(session);
    if (cancel_flag && cancel_flag->load(std::memory_order_relaxed))
      res.error_code = QStringLiteral("CANCELLED");
    else if (err == ERROR_WINHTTP_TIMEOUT)
      res.error_code = QStringLiteral("TIMEOUT");
    else
      res.error_code = QStringLiteral("NETWORK_ERROR");
    return res;
  }

  DWORD status_code = 0;
  DWORD status_size = sizeof(status_code);
  if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size,
                           WINHTTP_NO_HEADER_INDEX) ||
      status_code != 200)
  {
    close_handle(request);
    close_handle(connect);
    close_handle(session);
    res.error_code = (status_code >= 300 && status_code < 400) ? QStringLiteral("REDIRECT_REJECTED")
                                                               : QStringLiteral("HTTP_REJECTED");
    return res;
  }

  wchar_t cl_buf[64]{};
  DWORD cl_len = sizeof(cl_buf);
  if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                          cl_buf, &cl_len, WINHTTP_NO_HEADER_INDEX))
  {
    bool ok = false;
    const qlonglong content_len = QString::fromWCharArray(cl_buf).trimmed().toLongLong(&ok);
    if (!ok || content_len < 0 || content_len > MAX_ENVELOPE_BYTES)
    {
      close_handle(request);
      close_handle(connect);
      close_handle(session);
      res.error_code = QStringLiteral("ENVELOPE_TOO_LARGE");
      return res;
    }
  }

  QByteArray body;
  std::vector<char> chunk(8192);
  while (true)
  {
    if (cancel_flag && cancel_flag->load(std::memory_order_relaxed))
    {
      close_handle(request);
      close_handle(connect);
      close_handle(session);
      res.error_code = QStringLiteral("CANCELLED");
      return res;
    }

    DWORD bytes_read = 0;
    if (!WinHttpReadData(request, chunk.data(), static_cast<DWORD>(chunk.size()), &bytes_read))
    {
      close_handle(request);
      close_handle(connect);
      close_handle(session);
      res.error_code = QStringLiteral("NETWORK_ERROR");
      return res;
    }
    if (bytes_read == 0)
      break;
    if (body.size() + static_cast<int>(bytes_read) > MAX_ENVELOPE_BYTES)
    {
      close_handle(request);
      close_handle(connect);
      close_handle(session);
      res.error_code = QStringLiteral("ENVELOPE_TOO_LARGE");
      return res;
    }
    body.append(chunk.data(), static_cast<int>(bytes_read));
  }

  close_handle(request);
  close_handle(connect);
  close_handle(session);
  res.ok = true;
  res.body = std::move(body);
  return res;
#else
  Q_UNUSED(cancel_flag);
  res.error_code = QStringLiteral("UNSUPPORTED_PLATFORM");
  return res;
#endif
}

}  // namespace HaokeUpdate
