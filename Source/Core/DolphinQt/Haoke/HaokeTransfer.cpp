// SPDX-License-Identifier: GPL-2.0-or-later
#include "DolphinQt/Haoke/HaokeTransfer.h"

#include <array>
#include <optional>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QtEndian>

#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#ifdef _MSC_VER
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#endif
#endif

#include <mz.h>
#include <mz_strm.h>
#include <mz_zip.h>
#include <mz_zip_rw.h>

namespace HaokeTransfer
{
namespace
{
constexpr qint64 SINGLE = 128LL << 20;
constexpr qint64 TOTAL = 512LL << 20;
constexpr int MAX_COUNT = 32768;
const QString MANIFEST = QStringLiteral("haoke-compact-backup.json");
const QString FORMAT = QStringLiteral("haoke-dolphin-compact-v2");
const QString TXN = QStringLiteral(".haoke-transfer-v2");
const QStringList ROOTS = {QStringLiteral("GC"), QStringLiteral("Wii/title"),
                           QStringLiteral("StateSaves"), QStringLiteral("Config"),
                           QStringLiteral("GameSettings"), QStringLiteral("HaokeCovers")};

bool Cancelled(Cancel c)
{
  return c && c->load();
}

bool Clean(const QString& name)
{
  static const QRegularExpression invalid(QStringLiteral(R"rx([\\<>:"|?*\x00-\x1f])rx"));
  static const QRegularExpression special(
      QStringLiteral(R"(^(con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\.|$))"),
      QRegularExpression::CaseInsensitiveOption);
  if (name.isEmpty() || name.size() > 1024 || name.contains(invalid))
    return false;
  const auto parts = name.split(QLatin1Char('/'));
  if (parts.size() > 64)
    return false;
  for (const auto& p : parts)
  {
    if (p.isEmpty() || p.endsWith(QLatin1Char('.')) || p.endsWith(QLatin1Char(' ')) ||
        special.match(p).hasMatch())
      return false;
  }
  return true;
}

bool Linked(const QString& path)
{
#ifdef _WIN32
  const auto attr = GetFileAttributesW(reinterpret_cast<LPCWSTR>(path.utf16()));
  return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT);
#else
  return QFileInfo(path).isSymLink();
#endif
}

bool Safe(const QString& root, const QString& rel)
{
  if (!Clean(rel))
    return false;
  auto cur = root;
  for (const auto& p : rel.split(QLatin1Char('/')))
  {
    cur = QDir(cur).filePath(p);
    if (Linked(cur))
      return false;
  }
  return true;
}

bool Move(const QString& from, const QString& to)
{
  if (!QDir().mkpath(QFileInfo(to).absolutePath()))
    return false;
#ifdef _WIN32
  // Never fall back to copy-and-delete (QFile::rename can do so on failure).
  return MoveFileExW(reinterpret_cast<LPCWSTR>(from.utf16()),
                     reinterpret_cast<LPCWSTR>(to.utf16()), MOVEFILE_WRITE_THROUGH) != 0;
#else
  return QFile::rename(from, to);
#endif
}

struct Slot
{
  QString id;
  int logical;
  bool thumb;

  QString State() const
  {
    const auto suffix = logical == 0 ? QStringLiteral("haoke_auto.sav") :
                                      QStringLiteral("s%1").arg(logical, 2, 10, QLatin1Char('0'));
    return QStringLiteral("StateSaves/%1.%2").arg(id, suffix);
  }

  QString Target() const
  {
    if (!thumb)
      return State();
    const auto suffix = logical == 0 ? QStringLiteral("auto") :
                                      QStringLiteral("s%1").arg(logical, 2, 10, QLatin1Char('0'));
    return QStringLiteral("StateSaves/HaokeThumbs/%1.%2.png").arg(id, suffix);
  }
};

std::optional<Slot> ParseSlot(const QString& name, Origin from)
{
  static const QRegularExpression number(QStringLiteral(R"(^StateSaves/([^/]+)\.s([0-9]{2})$)"));
  static const QRegularExpression automatic(QStringLiteral(R"(^StateSaves/([^/]+)\.haoke_auto\.sav$)"));
  static const QRegularExpression mobile(QStringLiteral(R"(^HaokeStateThumbs/([^/]+)_(?:slot_([0-9])|auto)\.jpg$)"));
  static const QRegularExpression desktop(QStringLiteral(R"(^StateSaves/HaokeThumbs/([^/]+)\.(?:s([0-9]{2})|auto)\.png$)"));
  if (const auto match = automatic.match(name); match.hasMatch())
    return Slot{match.captured(1), 0, false};
  auto m = number.match(name);
  const bool thumb = !m.hasMatch();
  if (thumb)
    m = (from == Origin::Android ? mobile : desktop).match(name);
  if (!m.hasMatch())
    return std::nullopt;
  if (m.captured(2).isEmpty())
    return Slot{m.captured(1), 0, true};
  const int logical = m.captured(2).toInt() + (from == Origin::Android ? 1 : 0);
  if (logical < 1 || logical > 10)
    return std::nullopt;
  return Slot{m.captured(1), logical, thumb};
}

bool ValidateState(const QString& path, const Slot& slot)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  const auto bytes = file.read(32);
  if (bytes.size() != 32 || bytes.first(6) != slot.id.toUtf8().leftJustified(6, '\0', true) ||
      qFromLittleEndian<quint32>(bytes.constData() + 8) != 0 ||
      qFromLittleEndian<quint32>(bytes.constData() + 24) != 0xBAADBABEu + 192)
    return false;
  const quint32 length = qFromLittleEndian<quint32>(bytes.constData() + 28);
  if (length > 4096 || !file.seek(32 + length))
    return false;
  const auto ext = file.read(16);
  return ext.size() == 16 && qFromLittleEndian<quint16>(ext.constData()) == 1 &&
         qFromLittleEndian<quint16>(ext.constData() + 2) <= 1 &&
         qFromLittleEndian<quint32>(ext.constData() + 4) == 0 &&
         qFromLittleEndian<quint64>(ext.constData() + 8) > 0 && file.pos() < file.size();
}

// Our redistributable Windows Qt build has no qjpeg plugin. Use the OS
// JPEG decoder explicitly, not the extension of the destination (.png).
QImage ReadThumbnail(const QString& path)
{
#ifdef _WIN32
  using Microsoft::WRL::ComPtr;
  const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(init) && init != RPC_E_CHANGED_MODE)
    return {};
  const auto decode = [&]() -> QImage {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    UINT width = 0;
    UINT height = 0;
    GUID format{};
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(reinterpret_cast<LPCWSTR>(path.utf16()),
             nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetContainerFormat(&format)) || format != GUID_ContainerFormatJpeg ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) ||
        !width || !height || width > 4096 || height > 4096 ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
      return {};
    QImage image(static_cast<int>(width), static_cast<int>(height), QImage::Format_ARGB32);
    if (image.isNull() || FAILED(converter->CopyPixels(nullptr, width * 4, width * height * 4,
                                                       image.bits())))
      return {};
    return image;
  };
  const QImage converted = decode();
  if (SUCCEEDED(init))
    CoUninitialize();
  return converted;
#else
  QImageReader image(path, "jpeg");
  const QSize size = image.size();
  return size.isEmpty() || size.width() > 4096 || size.height() > 4096 ? QImage() : image.read();
#endif
}

struct Reader
{
  void* handle = mz_zip_reader_create();
  ~Reader()
  {
    if (handle)
    {
      mz_zip_reader_close(handle);
      mz_zip_reader_delete(&handle);
    }
  }
};

Result ReadEntry(void* handle, const Entry& entry, QIODevice* out, Cancel cancel)
{
  if (mz_zip_reader_entry_open(handle) != MZ_OK)
    return {Error::Read, entry.path};
  qint64 bytes = 0;
  std::array<char, 64 * 1024> block;
  Error error = Error::None;
  for (;;)
  {
    const auto n = mz_zip_reader_entry_read(handle, block.data(), static_cast<int32_t>(block.size()));
    if (Cancelled(cancel))
      error = Error::Cancelled;
    else if (n < 0 || bytes + n > entry.bytes)
      error = Error::Read;
    else if (n == 0)
      break;
    else if (out && out->write(block.data(), n) != n)
      error = Error::Write;
    if (error != Error::None)
      break;
    bytes += n;
  }
  const int rc = mz_zip_reader_entry_close(handle);
  if (error == Error::None && (rc != MZ_OK || bytes != entry.bytes))
    error = Error::Read;
  return {error, entry.path};
}

// Index, validation and extraction all pass through the same size and path checks.
Result Walk(const QString& zip, Index* index, Cancel cancel, const QString& stage = {},
            const Plan* plan = nullptr, Origin from = Origin::Unknown)
{
  Reader reader;
  void* h = reader.handle;
  if (!h || mz_zip_reader_open_file(h, zip.toUtf8().constData()) != MZ_OK)
    return {Error::Invalid, zip};
  *index = {};
  QSet<QString> names;
  QHash<QString, QString> targets;
  if (plan)
    for (const auto& i : plan->items)
      targets.insert(i.source, i.target);
  qint64 bytes = 0;
  int count = 0;
  QByteArray meta;
  int rc = mz_zip_reader_goto_first_entry(h);
  for (; rc == MZ_OK; rc = mz_zip_reader_goto_next_entry(h))
  {
    if (Cancelled(cancel))
      return {Error::Cancelled};
    mz_zip_file* f = nullptr;
    if (mz_zip_reader_entry_get_info(h, &f) != MZ_OK || !f || !f->filename || ++count > MAX_COUNT + 1)
      return {Error::Invalid};
    const auto raw = QByteArray(f->filename, f->filename_size);
    QString path = QString::fromUtf8(raw);
    const bool dir = mz_zip_reader_entry_is_dir(h) == MZ_OK;
    if (dir && path.endsWith(QLatin1Char('/')))
      path.chop(1);
    if (!raw.isValidUtf8() || !Clean(path) || names.contains(path.toCaseFolded()) ||
        mz_zip_attrib_is_symlink(f->external_fa, f->version_madeby) == MZ_OK)
      return {Error::Invalid, path};
    names.insert(path.toCaseFolded());
    if (dir)
      continue;
    const Entry entry{path, f->uncompressed_size, f->crc, static_cast<qint64>(f->modified_date)};
    if (entry.bytes < 0 || entry.bytes > SINGLE)
      return {Error::Limit, path};
    if (path == MANIFEST)
    {
      if (entry.bytes <= 0 || entry.bytes > (2 << 20))
        return {Error::Invalid, path};
      QBuffer buffer(&meta);
      buffer.open(QIODevice::WriteOnly);
      if (auto r = ReadEntry(h, entry, &buffer, cancel); !r.Ok())
        return r;
      continue;
    }
    if (!IsAllowed(path))
    {
      ++index->ignored;
      continue;
    }
    bytes += entry.bytes;
    if (bytes > TOTAL)
      return {Error::Limit, path};
    index->entries.append(entry);
    const QString target = targets.value(path);
    if (target.isEmpty())
    {
      if (!plan)
        if (auto r = ReadEntry(h, entry, nullptr, cancel); !r.Ok())
          return r;
      continue;
    }

    if (!Safe(stage, target))
      return {Error::Invalid, target};
    const QString staged = QDir(stage).filePath(target);
    if (!QDir().mkpath(QFileInfo(staged).absolutePath()))
      return {Error::Write, target};
    QFile output(staged);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly))
      return {Error::Write, target};
    if (auto r = ReadEntry(h, entry, &output, cancel); !r.Ok())
      return r;
    if (!output.flush())
      return {Error::Write, target};
    if (entry.timestamp > 0)
      output.setFileTime(QDateTime::fromSecsSinceEpoch(entry.timestamp), QFileDevice::FileModificationTime);
    output.close();

    if (from == Origin::Android)
    {
      if (const auto slot = ParseSlot(path, from))
      {
        if (slot->thumb)
        {
          const QImage converted = ReadThumbnail(staged);
          if (converted.isNull() || !converted.save(staged, "PNG"))
            return {Error::Write, path};
        }
        else if (!ValidateState(staged, *slot))
          return {Error::State, path};
      }
    }
  }
  if (rc != MZ_END_OF_LIST)
    return {Error::Read};
  if (index->entries.isEmpty())
    return {Error::Empty};
  if (!meta.isEmpty())
  {
    const auto obj = QJsonDocument::fromJson(meta).object();
    if (obj.value(QStringLiteral("fileCount")).toInt(-1) != index->entries.size() ||
        obj.value(QStringLiteral("totalBytes")).toInteger(-1) != bytes)
      return {Error::Invalid, MANIFEST};
    if (obj.value(QStringLiteral("format")).toString() == QStringLiteral("haoke-dolphin-compact-v1"))
      index->origin = Origin::Android;
    else if (obj.value(QStringLiteral("format")).toString() == FORMAT)
    {
      const QString source = obj.value(QStringLiteral("source")).toString();
      if (source == QStringLiteral("windows"))
        index->origin = Origin::Windows;
      else if (source == QStringLiteral("android"))
        index->origin = Origin::Android;
    }
    if (index->origin == Origin::Unknown)
      return {Error::Invalid, MANIFEST};
  }
  return {};
}

bool FinishTransaction(const QString& user)
{
  const auto dir = QDir(user).filePath(TXN);
  if (!QFileInfo::exists(dir))
    return !Linked(dir);
  if (Linked(dir) || !QFileInfo(dir).isDir())
    return false;
  const auto pending = QDir(dir).filePath(QStringLiteral("pending"));
  const auto done = QDir(dir).filePath(QStringLiteral("committed"));
  if (Linked(pending) || Linked(done))
    return false;
  if (QFileInfo::exists(pending) && !QFileInfo::exists(done))
  {
    QFile journal(pending);
    if (!journal.open(QIODevice::ReadOnly) || journal.size() > (64 << 20))
      return false;
    const auto data = QJsonDocument::fromJson(journal.readAll());
    journal.close();
    if (!data.isArray() || data.array().isEmpty())
      return false;
    const auto records = data.array();
    for (qsizetype i = records.size(); i > 0; --i)
    {
      const auto obj = records.at(i - 1).toObject();
      const auto name = obj.value(QStringLiteral("path")).toString();
      const auto old_rel = QStringLiteral("old/") + name;
      const auto new_rel = QStringLiteral("new/") + name;
      if (!obj.value(QStringLiteral("exists")).isBool() || !IsAllowed(name) || !Safe(user, name) ||
          !Safe(dir, old_rel) || !Safe(dir, new_rel))
        return false;
      const auto dest = QDir(user).filePath(name);
      const auto old_file = QDir(dir).filePath(old_rel);
      const auto new_file = QDir(dir).filePath(new_rel);
      if (QFileInfo::exists(old_file) || !obj.value(QStringLiteral("exists")).toBool())
      {
        if (!QFileInfo::exists(new_file) && QFileInfo::exists(dest) && !Move(dest, new_file))
          return false;
        if (QFileInfo::exists(old_file) && !Move(old_file, dest))
          return false;
      }
    }
  }
  if (QFileInfo::exists(pending) && !QFile::remove(pending))
    return false;
  return QDir(dir).removeRecursively();
}

struct Writer
{
  void* handle = mz_zip_writer_create();
  ~Writer()
  {
    if (handle)
      mz_zip_writer_delete(&handle);
  }
};

bool WriteJson(const QString& path, const QJsonArray& value)
{
  QSaveFile file(path);
  const auto data = QJsonDocument(value).toJson(QJsonDocument::Compact);
  return data.size() <= (64 << 20) && file.open(QIODevice::WriteOnly) &&
         file.write(data) == data.size() && file.commit();
}

}  // namespace

bool IsAllowed(const QString& name)
{
  if (!Clean(name))
    return false;
  for (const auto& root : ROOTS)
    if (name.startsWith(root + QLatin1Char('/')))
      return true;
  return name.startsWith(QStringLiteral("HaokeStateThumbs/")) ||
         name.startsWith(QStringLiteral("HaokeMeta/"));
}

bool Recover(const QString& user)
{
  if (!QFileInfo::exists(user))
    return true;
  QLockFile lock(QDir(user).filePath(QStringLiteral(".haoke-transfer.lock")));
  return lock.tryLock() && FinishTransaction(user);
}

Result Inspect(const QString& zip, Index* index, Cancel cancel)
{
  return Walk(zip, index, cancel);
}

Result Review(const QString& user, const Index& index, const Options& options, Plan* plan)
{
  *plan = {};
  const Origin source = index.origin == Origin::Unknown ? options.source : index.origin;
  if (source == Origin::Unknown)
    return {Error::Invalid};
  QSet<QString> targets;
  QSet<QString> states;
  for (const auto& entry : index.entries)
    if (const auto s = ParseSlot(entry.path, source); s && !s->thumb)
      states.insert(s->State());
  for (const auto& entry : index.entries)
  {
    const auto& p = entry.path;
    const auto slot = ParseSlot(p, source);
    QString target = p;
    if (slot)
    {
      if ((slot->logical == 0 && !options.automatic) || (slot->logical == 10 && !options.quick) ||
          (slot->thumb && source == Origin::Android && !states.contains(slot->State())))
        continue;
      target = slot->Target();
    }
    else if (!p.startsWith(QStringLiteral("GC/")) && !p.startsWith(QStringLiteral("Wii/title/")) &&
             !(source == Origin::Windows && p.startsWith(QStringLiteral("StateSaves/"))) &&
             !(options.covers && p.startsWith(QStringLiteral("HaokeCovers/"))) &&
             !(options.settings && (p.startsWith(QStringLiteral("GameSettings/")) ||
                                     p.startsWith(QStringLiteral("Config/")))))
    {
      continue;
    }
    if (!IsAllowed(target) || targets.contains(target.toCaseFolded()) || !Safe(user, target))
      return {Error::Invalid, target};
    targets.insert(target.toCaseFolded());
    if (QFileInfo::exists(QDir(user).filePath(target)) ||
        (slot && slot->thumb && QFileInfo::exists(QDir(user).filePath(slot->State()))))
    {
      ++plan->conflicts;
      if (!options.overwrite)
        continue;
    }
    plan->items.append({p, target});
    plan->bytes += entry.bytes;
  }
  plan->skipped = index.ignored + static_cast<int>(index.entries.size() - plan->items.size());
  return {};
}

Result Restore(const QString& user, const QString& zip, const Index& index, const Options& options,
               const Plan& preview, Cancel cancel)
{
  if (!QDir().mkpath(user))
    return {Error::Write, user};
  const QDir root(user);
  QLockFile lock(root.filePath(QStringLiteral(".haoke-transfer.lock")));
  if (!lock.tryLock())
    return {Error::Locked};
  if (!FinishTransaction(user))
    return {Error::Recovery};
  Plan plan;
  if (auto r = Review(user, index, options, &plan); !r.Ok())
    return r;
  if (plan != preview)
    return {Error::Changed};
  if (plan.items.isEmpty())
    return {Error::Empty};
  const auto space = QStorageInfo(user).bytesAvailable();
  if (space >= 0 && space < plan.bytes)
    return {Error::Write, user};
  const QString dir = root.filePath(TXN);
  const QString stage = QDir(dir).filePath(QStringLiteral("new"));
  if (!root.mkdir(TXN) || !QDir().mkpath(stage))
    return {Error::Write, dir};
  const auto perform = [&]() -> Result {
    Index check;
    const auto source = index.origin == Origin::Unknown ? options.source : index.origin;
    if (auto r = Walk(zip, &check, cancel, stage, &plan, source); !r.Ok())
      return r;
    if (check != index)
      return {Error::Changed};

    QJsonArray journal;
    for (const auto& item : plan.items)
    {
      const auto& name = item.target;
      QFileInfo dest(root.filePath(name));
      if (!Safe(user, name) || (dest.exists() && (!dest.isFile() || !options.overwrite)))
        return {Error::Changed, name};
      journal.append(QJsonObject{{QStringLiteral("path"), name}, {QStringLiteral("exists"), dest.exists()}});
    }
    if (!WriteJson(QDir(dir).filePath(QStringLiteral("pending")), journal))
      return {Error::Write};
    for (qsizetype i = 0; i < plan.items.size(); ++i)
    {
      const auto& name = plan.items.at(i).target;
      const auto dst = root.filePath(name);
      if (Cancelled(cancel))
        return {Error::Cancelled};
      if (!Safe(user, name))
        return {Error::Invalid, name};
      if (journal.at(i).toObject().value(QStringLiteral("exists")).toBool() &&
          !Move(dst, QDir(dir).filePath(QStringLiteral("old/") + name)))
        return {Error::Locked, name};
      if (!Move(QDir(stage).filePath(name), dst))
        return {Error::Write, name};
    }
    if (Cancelled(cancel))
      return {Error::Cancelled};
    if (!WriteJson(QDir(dir).filePath(QStringLiteral("committed")), {}))
      return {Error::Write};
    return {Error::None, {}, static_cast<int>(plan.items.size()), plan.skipped};
  };
  auto result = perform();
  if (!FinishTransaction(user) && !result.Ok())
    return {Error::Recovery, result.file};
  return result;
}

Result Export(const QString& user, const QString& zip, Cancel cancel)
{
  QDir root(user);
  QLockFile lock(root.filePath(QStringLiteral(".haoke-transfer.lock")));
  if (!lock.tryLock())
    return {Error::Locked};
  if (!FinishTransaction(user))
    return {Error::Recovery};
  const auto target = QFileInfo(zip).absoluteFilePath();
  QStringList files;
  QSet<QString> unique;
  qint64 total = 0;
  for (const auto& top : ROOTS)
  {
    if (!Safe(user, top))
      return {Error::Invalid, top};
    const auto source = root.filePath(top);
    if (target.startsWith(source + QLatin1Char('/'), Qt::CaseInsensitive))
      return {Error::Invalid, target};
    QDirIterator it(source, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot |
                      QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
      const auto file = it.next();
      const auto info = it.fileInfo();
      const auto path = root.relativeFilePath(file);
      if (Cancelled(cancel))
        return {Error::Cancelled};
      if (!Safe(user, path) || !info.isReadable())
        return {Error::Read, path};
      if (info.isDir())
        continue;
      if (!info.isFile() || !IsAllowed(path) || unique.contains(path.toCaseFolded()))
        return {Error::Invalid, path};
      if (files.size() >= MAX_COUNT || info.size() > SINGLE || info.size() > TOTAL - total)
        return {Error::Limit, path};
      total += info.size();
      files.append(path);
      unique.insert(path.toCaseFolded());
    }
  }
  if (files.isEmpty())
    return {Error::Empty};

  // A closed QTemporaryFile can still hold its Windows handle. Reserve an
  // adjacent private directory so minizip owns the sole handle to its ZIP.
  QTemporaryDir temp(QFileInfo(target).absolutePath() + QStringLiteral("/.haoke-export-XXXXXX"));
  if (!temp.isValid())
    return {Error::Write, zip};
  const auto temp_path = temp.filePath(QStringLiteral("backup.zip"));
  Writer writer;
  void* h = writer.handle;
  if (!h || mz_zip_writer_open_file(h, temp_path.toUtf8().constData(), 0, 0) != MZ_OK)
    return {Error::Write, zip};
  mz_zip_writer_set_compress_method(h, MZ_COMPRESS_METHOD_DEFLATE);
  mz_zip_writer_set_compress_level(h, MZ_COMPRESS_LEVEL_DEFAULT);
  QJsonArray records;
  const auto create = [&]() -> Result {
    for (const auto& name : files)
    {
      if (Cancelled(cancel))
        return {Error::Cancelled};
      const auto path = root.filePath(name);
      const QFileInfo info(path);
      if (mz_zip_writer_add_file(h, path.toUtf8().constData(), name.toUtf8().constData()) != MZ_OK)
        return {Error::Read, name};
      if (const auto s = ParseSlot(name, Origin::Windows))
      {
        const auto kind = s->logical == 0 ? QStringLiteral("auto") :
                          s->logical == 10 ? QStringLiteral("quick") : QStringLiteral("manual");
        records.append(QJsonObject{{QStringLiteral("path"), name}, {QStringLiteral("game"), s->id}, {QStringLiteral("slot"), s->logical},
                                  {QStringLiteral("kind"), kind}, {QStringLiteral("thumbnail"), s->thumb},
                                  {QStringLiteral("timeMs"), info.lastModified().toMSecsSinceEpoch()}});
      }
    }
    QJsonObject obj{{QStringLiteral("format"), FORMAT}, {QStringLiteral("source"), QStringLiteral("windows")},
                    {QStringLiteral("fileCount"), static_cast<int>(files.size())}, {QStringLiteral("totalBytes"), total},
                    {QStringLiteral("stateVersion"), 192}, {QStringLiteral("exportedAtMs"), QDateTime::currentMSecsSinceEpoch()},
                    {QStringLiteral("slots"), records}};
    auto data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (data.size() > (2 << 20))
      return {Error::Limit};
    mz_zip_file meta{};
    const auto manifest_name = MANIFEST.toUtf8();
    meta.filename = manifest_name.constData();
    meta.modified_date = static_cast<time_t>(QDateTime::currentSecsSinceEpoch());
    meta.flag = MZ_ZIP_FLAG_UTF8;
    meta.compression_method = MZ_COMPRESS_METHOD_DEFLATE;
    if (mz_zip_writer_add_buffer(h, data.data(), static_cast<int32_t>(data.size()), &meta) != MZ_OK)
      return {Error::Write};
    return {};
  };
  auto result = create();
  const int rc = mz_zip_writer_close(h);
  if (!result.Ok())
    return result;
  if (rc != MZ_OK)
    return {Error::Write, zip};
  Index verified;
  if (auto r = Inspect(temp_path, &verified, cancel); !r.Ok())
    return r;
  if (verified.entries.size() != files.size() || verified.origin != Origin::Windows)
    return {Error::Read};
  if (Cancelled(cancel))
    return {Error::Cancelled};
#ifdef _WIN32
  if (!MoveFileExW(reinterpret_cast<LPCWSTR>(temp_path.utf16()),
                   reinterpret_cast<LPCWSTR>(target.utf16()),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    return {Error::Write, zip};
#else
  if (!QFile::rename(temp_path, target))
    return {Error::Write, zip};
#endif
  return {Error::None, {}, static_cast<int>(files.size())};
}
}  // namespace HaokeTransfer
