// SPDX-License-Identifier: GPL-2.0-or-later
#include "DolphinQt/Haoke/HaokeTransfer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cstdio>
#include <windows.h>

namespace
{
using namespace HaokeTransfer;
int failures;
int checks;

void Check(bool good, const char* label)
{
  std::printf("%s %s\n", good ? "PASS" : "FAIL", label);
  ++checks;
  failures += !good;
}

void Put(const QString& path, const QByteArray& value)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly) || f.write(value) != value.size())
    qFatal("test fixture creation failed");
}

QByteArray Read(const QString& path)
{
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

int Interop(const QStringList& args)
{
  const auto user = args.at(2);
  const auto zip = args.at(3);
  Result result;
  if (args.at(1) == QStringLiteral("export"))
    result = Export(user, zip);
  else
  {
    Index index;
    result = Inspect(zip, &index);
    if (result.Ok())
    {
      Options options;
      options.source = Origin::Android;
      options.overwrite = true;
      Plan preview;
      result = Review(user, index, options, &preview);
      if (result.Ok())
        result = Restore(user, zip, index, options, preview);
    }
  }
  std::printf("error=%d written=%d skipped=%d entry=%s\n", static_cast<int>(result.error),
              result.written, result.skipped, result.file.toUtf8().constData());
  return result.Ok() ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  if (app.arguments().size() == 4)
    return Interop(app.arguments());
  QTemporaryDir dir;
  if (!dir.isValid())
    return 2;
  const auto src = dir.filePath(QStringLiteral("src"));
  const auto dst = dir.filePath(QStringLiteral("dst"));
  const auto zip = dir.filePath(QStringLiteral("transfer.zip"));
  const auto a = QStringLiteral("/StateSaves/RMGE01.s01");
  const auto b = QStringLiteral("/StateSaves/RMGE01.s02");
  const auto ini = QStringLiteral("/Config/Dolphin.ini");
  QDir().mkpath(src);
  Check(!Export(src, zip).Ok() && !QFile::exists(zip), "zero-item export is not success");
  Check(!IsAllowed(QStringLiteral("Config/../bad")) && !IsAllowed(QStringLiteral("C:/GC/a")) &&
            !IsAllowed(QStringLiteral("GC/file:stream")) && !IsAllowed(QStringLiteral("GC/NUL")) &&
            !IsAllowed(QStringLiteral("GC//x")) && !IsAllowed(QStringLiteral("Cache/x")),
        "unsafe, ambiguous, and unrelated names rejected");
  Put(src + a, "new-A");
  Put(src + b, "new-B");
  Put(src + ini, "source graphics");
  Put(src + QStringLiteral("/Cache/skip"), "cache");
  Put(dst + a, "old-A");
  Put(dst + b, "old-B");
  Put(dst + ini, "local graphics");
  auto result = Export(src, zip);
  Check(result.Ok() && result.written == 3, "export includes saves and config but excludes cache");
  Index index;
  Check(Inspect(zip, &index).Ok() && index.origin == Origin::Windows, "verified v2 Windows manifest");
  Options options;
  Plan plan;
  Check(Review(dst, index, options, &plan).Ok() && plan.conflicts == 2 && plan.items.empty(),
        "default preserves conflicts and settings");
  Check(Restore(dst, zip, index, options, plan).error == Error::Empty, "empty selection rejected");
  options.overwrite = true;
  Check(Review(dst, index, options, &plan).Ok() && plan.items.size() == 2, "progress-only plan");
  const auto locked = dst + b;
  HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(locked.utf16()), GENERIC_READ, 0, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  Check(handle != INVALID_HANDLE_VALUE, "second slot held exclusively");
  result = Restore(dst, zip, index, options, plan);
  CloseHandle(handle);
  Check(!result.Ok() && result.written == 0 && Read(dst + a) == "old-A" && Read(dst + b) == "old-B",
        "second file locked, first file rolled back");
  Check(!QFileInfo::exists(dst + QStringLiteral("/.haoke-transfer-v2")), "no partial transaction");
  std::atomic_bool cancel{true};
  result = Restore(dst, zip, index, options, plan, &cancel);
  Check(result.error == Error::Cancelled && Read(dst + a) == "old-A", "cancel preserves original");
  result = Restore(dst, zip, index, options, plan);
  Check(result.Ok() && result.written == 2 && result.skipped == 1 && Read(dst + a) == "new-A" &&
            Read(dst + b) == "new-B" && Read(dst + ini) == "local graphics",
        "retry succeeds and local preferences survive");
  const auto prior = Read(zip);
  const auto lock_src = src + b;
  handle = CreateFileW(reinterpret_cast<LPCWSTR>(lock_src.utf16()), GENERIC_READ, 0, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  const auto failed = Export(src, zip);
  CloseHandle(handle);
  Check(!failed.Ok() && Read(zip) == prior, "failed export leaves previous ZIP intact");
  Put(zip, prior.left(prior.size() / 2));
  Check(!Restore(dst, zip, index, options, plan).Ok() && Read(dst + a) == "new-A",
        "truncated archive never committed");
  const auto txn = dst + QStringLiteral("/.haoke-transfer-v2");
  Put(txn + QStringLiteral("/old") + a, "before crash");
  Put(txn + QStringLiteral("/pending"), R"([{"path":"StateSaves/RMGE01.s01","exists":true}])");
  Check(Recover(dst) && Read(dst + a) == "before crash" && Recover(dst), "startup rollback idempotent");
  Put(txn + QStringLiteral("/old") + a, "obsolete");
  Put(txn + QStringLiteral("/pending"), R"([{"path":"StateSaves/RMGE01.s01","exists":true}])");
  Put(txn + QStringLiteral("/committed"), "[]");
  Check(Recover(dst) && Read(dst + a) == "before crash", "post-commit cleanup keeps new version");
  std::printf("%d/%d passed\n", checks - failures, checks);
  return failures ? 1 : 0;
}
