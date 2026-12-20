// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <QList>
#include <QString>
#include <QStringList>

namespace HaokeTransfer
{
enum class Origin { Unknown, Android, Windows };
enum class Error { None, Cancelled, Invalid, Limit, Empty, Read, Write, Locked, State, Recovery, Changed };
struct Entry
{
  QString path;
  qint64 bytes = 0;
  quint32 crc = 0;
  qint64 timestamp = 0;
  bool operator==(const Entry&) const = default;
};
struct Index
{
  Origin origin = Origin::Unknown;
  QList<Entry> entries;
  int ignored = 0;
  bool operator==(const Index&) const = default;
};
struct Options
{
  Origin source = Origin::Unknown;
  bool overwrite = false;
  bool settings = false;
  bool covers = false;
  bool quick = true;
  bool automatic = true;
};
struct Item
{
  QString source;
  QString target;
  bool operator==(const Item&) const = default;
};
struct Plan
{
  QList<Item> items;
  int conflicts = 0;
  int skipped = 0;
  qint64 bytes = 0;
  bool operator==(const Plan&) const = default;
};
struct Result
{
  Error error = Error::None;
  QString file;
  int written = 0;
  int skipped = 0;
  bool Ok() const { return error == Error::None; }
};
using Cancel = const std::atomic_bool*;
bool IsAllowed(const QString& name);
bool Recover(const QString& user);
Result Inspect(const QString& zip, Index* index, Cancel cancel = nullptr);
Result Review(const QString& user, const Index& index, const Options& options, Plan* plan);
Result Restore(const QString& user, const QString& zip, const Index& index, const Options& options,
               const Plan& preview, Cancel cancel = nullptr);
Result Export(const QString& user, const QString& zip, Cancel cancel = nullptr);
}  // namespace HaokeTransfer
