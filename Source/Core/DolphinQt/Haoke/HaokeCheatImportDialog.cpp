// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeCheatImportDialog.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStringConverter>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>

#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/IniFile.h"
#include "Core/ActionReplay.h"
#include "Core/Config/MainSettings.h"
#include "Core/ConfigManager.h"
#include "Core/GeckoCodeConfig.h"

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/QtUtils/DolphinFileDialog.h"
#include "DolphinQt/QtUtils/ModalMessageBox.h"

namespace
{
bool IsValidStrictUtf8(const QByteArray& bytes)
{
  auto decoder = QStringDecoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
  const QString decoded = decoder(bytes);
  return !decoder.hasError() && !decoded.contains(QChar::ReplacementCharacter);
}

#ifdef _WIN32
bool DecodeWithWindowsCodePage(const QByteArray& bytes, UINT cp, QString& out)
{
  if (bytes.isEmpty())
  {
    out.clear();
    return true;
  }
  const int wlen = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, bytes.constData(),
                                       static_cast<int>(bytes.size()), nullptr, 0);
  if (wlen <= 0)
    return false;
  std::wstring wide(static_cast<size_t>(wlen), L'\0');
  if (MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, bytes.constData(),
                          static_cast<int>(bytes.size()), wide.data(), wlen) <= 0)
  {
    return false;
  }
  out = QString::fromStdWString(wide);
  return true;
}
#endif
}  // namespace

QString HaokeCheatImportDialog::DecodeChineseTextBytes(const QByteArray& bytes,
                                                       QString* out_encoding)
{
  if (bytes.startsWith("\xEF\xBB\xBF"))
  {
    if (out_encoding)
      *out_encoding = QStringLiteral("UTF-8 BOM");
    return QString::fromUtf8(bytes.mid(3));
  }
  if (IsValidStrictUtf8(bytes))
  {
    if (out_encoding)
      *out_encoding = QStringLiteral("UTF-8");
    return QString::fromUtf8(bytes);
  }
#ifdef _WIN32
  QString decoded;
  if (DecodeWithWindowsCodePage(bytes, 54936, decoded))  // GB18030
  {
    if (out_encoding)
      *out_encoding = QStringLiteral("GB18030");
    return decoded;
  }
  if (DecodeWithWindowsCodePage(bytes, 936, decoded))  // GBK
  {
    if (out_encoding)
      *out_encoding = QStringLiteral("GBK");
    return decoded;
  }
#endif
  if (out_encoding)
    *out_encoding = QStringLiteral("UTF-8 (fallback)");
  return QString::fromUtf8(bytes);
}

HaokeCheatImportDialog::ParsedCheats HaokeCheatImportDialog::ParseCheatText(const QString& text,
                                                                            bool default_as_ar)
{
  ParsedCheats result;
  enum class Section
  {
    Auto,
    Gecko,
    AR,
    Ignored,
  };
  Section section = default_as_ar ? Section::AR : Section::Auto;

  QString current_name;
  QString current_creator;
  std::vector<std::string> current_notes;
  std::vector<std::pair<u32, u32>> current_pairs;

  const QRegularExpression hex_pair_re(QStringLiteral(R"(^\s*([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s*$)"));

  auto flush_current = [&] {
    if (current_name.isEmpty() || current_pairs.empty())
    {
      current_name.clear();
      current_creator.clear();
      current_notes.clear();
      current_pairs.clear();
      return;
    }

    const bool as_ar = (section == Section::AR);
    if (as_ar)
    {
      ActionReplay::ARCode ar;
      ar.name = current_name.toStdString();
      ar.enabled = false;
      ar.user_defined = true;
      for (const auto& [addr, val] : current_pairs)
        ar.ops.emplace_back(addr, val);
      result.ar_codes.push_back(std::move(ar));
    }
    else
    {
      Gecko::GeckoCode gc;
      gc.name = current_name.toStdString();
      gc.creator = current_creator.toStdString();
      gc.notes = current_notes;
      gc.enabled = false;
      gc.user_defined = true;
      for (const auto& [addr, val] : current_pairs)
      {
        Gecko::GeckoCode::Code c;
        c.address = addr;
        c.data = val;
        gc.codes.push_back(c);
      }
      result.gecko_codes.push_back(std::move(gc));
    }

    current_name.clear();
    current_creator.clear();
    current_notes.clear();
    current_pairs.clear();
  };

  const QStringList lines = text.split(QRegularExpression(QStringLiteral(R"(\r\n|\r|\n)")));
  for (const QString& raw_line : lines)
  {
    const QString line = raw_line.trimmed();
    if (line.isEmpty())
      continue;

    if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']')))
    {
      flush_current();
      const QString sec = line.mid(1, line.size() - 2).trimmed().toLower();
      if (sec == QStringLiteral("gecko"))
        section = Section::Gecko;
      else if (sec == QStringLiteral("actionreplay"))
        section = Section::AR;
      else if (sec.contains(QStringLiteral("enabled")))
        section = Section::Ignored;
      else
        section = Section::Ignored;
      continue;
    }

    if (section == Section::Ignored)
      continue;

    if (line.startsWith(QLatin1Char('$')))
    {
      flush_current();
      QString title = line.mid(1).trimmed();
      // Support Dolphin INI format "$Name [Creator]"
      const int lb = title.lastIndexOf(QLatin1Char('['));
      const int rb = title.lastIndexOf(QLatin1Char(']'));
      if (lb > 0 && rb == title.size() - 1 && rb > lb + 1)
      {
        current_creator = title.mid(lb + 1, rb - lb - 1).trimmed();
        title = title.left(lb).trimmed();
      }
      current_name = title;
      continue;
    }

    if (line.startsWith(QLatin1Char('*')))
    {
      if (!current_name.isEmpty())
        current_notes.push_back(line.mid(1).trimmed().toStdString());
      continue;
    }

    const QRegularExpressionMatch m = hex_pair_re.match(line);
    if (m.hasMatch())
    {
      bool ok1 = false;
      bool ok2 = false;
      const u32 addr = m.captured(1).toUInt(&ok1, 16);
      const u32 val = m.captured(2).toUInt(&ok2, 16);
      if (ok1 && ok2)
      {
        if (current_name.isEmpty())
          current_name = HaokeWin::Tr("未命名金手指", "Unnamed Cheat");
        current_pairs.emplace_back(addr, val);
      }
      continue;
    }

    // Support Chinese forum style: plain text title line followed by hex lines without leading '$'
    if (current_pairs.empty() && !line.startsWith(QLatin1Char('#')) &&
        !line.startsWith(QStringLiteral("//")) && !line.startsWith(QLatin1Char(';')))
    {
      current_name = line;
    }
  }
  flush_current();
  return result;
}

HaokeCheatImportDialog::HaokeCheatImportDialog(std::string game_id, u16 game_revision,
                                               const QString& game_title, QWidget* parent)
    : QDialog(parent), m_game_id(std::move(game_id)), m_game_revision(game_revision)
{
  setWindowTitle(HaokeWin::Tr("导入中文金手指（Gecko / AR）", "Import Chinese Cheats (Gecko / AR)"));
  setMinimumSize(640, 500);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(18, 16, 18, 16);
  root->setSpacing(10);

  auto* header = new QFrame(this);
  header->setProperty("haokeCard", true);
  auto* hl = new QVBoxLayout(header);
  hl->setContentsMargins(14, 12, 14, 12);
  hl->setSpacing(4);

  auto* title_lbl = new QLabel(
      HaokeWin::Tr("目标游戏：%1（%2）", "Target Game: %1 (%2)")
          .arg(game_title.isEmpty() ? QString::fromStdString(m_game_id) : game_title,
               QString::fromStdString(m_game_id)),
      header);
  title_lbl->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700;"));
  auto* hint_lbl = new QLabel(
      HaokeWin::Tr(
          "支持导入 .txt / .ini 文件或从剪贴板直接粘贴，自动识别 UTF-8 / GB18030 / GBK 编码，"
          "自动区分 [Gecko] 与 [ActionReplay] 分段（未标分段默认按 Gecko 导入，同名代码自动去重）。",
          "Load from .txt/.ini or paste from clipboard. Auto-detects UTF-8/GB18030/GBK encoding "
          "and separates [Gecko] and [ActionReplay] sections (unlabeled codes import as Gecko; duplicates skipped)."),
      header);
  hint_lbl->setWordWrap(true);
  hint_lbl->setStyleSheet(QStringLiteral("font-size: 12px; color: #60687C;"));
  hl->addWidget(title_lbl);
  hl->addWidget(hint_lbl);
  root->addWidget(header);

  auto* top_btns = new QHBoxLayout;
  auto* file_btn = new QPushButton(HaokeWin::Tr("📂 选择 .txt / .ini 文件...", "📂 Open .txt / .ini..."), this);
  connect(file_btn, &QPushButton::clicked, this, &HaokeCheatImportDialog::OnLoadFile);
  auto* paste_btn = new QPushButton(HaokeWin::Tr("📋 从剪贴板粘贴", "📋 Paste Clipboard"), this);
  connect(paste_btn, &QPushButton::clicked, this, &HaokeCheatImportDialog::OnPasteClipboard);
  top_btns->addWidget(file_btn);
  top_btns->addWidget(paste_btn);
  top_btns->addStretch(1);
  root->addLayout(top_btns);

  m_editor = new QTextEdit(this);
  m_editor->setPlaceholderText(HaokeWin::Tr(
      "示例：\n[Gecko]\n$无限生命\n04123456 00000063\n\n[ActionReplay]\n$金钱最大\n04654321 000F423F",
      "Example:\n[Gecko]\n$Infinite Health\n04123456 00000063\n\n[ActionReplay]\n$Max Money\n04654321 000F423F"));
  connect(m_editor, &QTextEdit::textChanged, this, &HaokeCheatImportDialog::OnPreviewChanged);
  root->addWidget(m_editor, 1);

  m_status_label = new QLabel(HaokeWin::Tr("尚未识别到金手指条目", "No cheat entries detected yet"), this);
  m_status_label->setStyleSheet(QStringLiteral("font-weight: 600;"));
  root->addWidget(m_status_label);

  auto* opts = new QHBoxLayout;
  m_enable_imported = new QCheckBox(HaokeWin::Tr("导入后默认勾选启用这些金手指", "Enable imported cheats"), this);
  m_enable_imported->setChecked(true);
  m_enable_global_cheats = new QCheckBox(HaokeWin::Tr("同时开启全局「启用金手指」开关", "Also turn on global Enable Cheats"), this);
  m_enable_global_cheats->setChecked(true);
  opts->addWidget(m_enable_imported);
  opts->addWidget(m_enable_global_cheats);
  opts->addStretch(1);
  root->addLayout(opts);

  auto* footer = new QHBoxLayout;
  footer->addStretch(1);
  auto* cancel_btn = new QPushButton(HaokeWin::Tr("取消", "Cancel"), this);
  connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);
  m_import_btn = new QPushButton(HaokeWin::Tr("确认导入到当前游戏", "Import to Game"), this);
  m_import_btn->setProperty("haokeRole", QStringLiteral("primary"));
  m_import_btn->setEnabled(false);
  connect(m_import_btn, &QPushButton::clicked, this, &HaokeCheatImportDialog::OnImportClicked);
  footer->addWidget(cancel_btn);
  footer->addWidget(m_import_btn);
  root->addLayout(footer);
}

void HaokeCheatImportDialog::OnLoadFile()
{
  const QString path = DolphinFileDialog::getOpenFileName(
      this, HaokeWin::Tr("选择金手指文件", "Select Cheat File"), QString(),
      QStringLiteral("%1 (*.txt *.ini);; %2 (*)")
          .arg(HaokeWin::Tr("金手指文本", "Cheat Text"), HaokeWin::Tr("所有文件", "All Files")));
  if (path.isEmpty())
    return;

  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
  {
    ModalMessageBox::warning(this, HaokeWin::Tr("读取失败", "Read Failed"),
                             HaokeWin::Tr("无法读取所选文件。", "Failed to read the selected file."));
    return;
  }
  const QByteArray raw = f.read(2 * 1024 * 1024);
  QString enc;
  const QString decoded = DecodeChineseTextBytes(raw, &enc);
  m_editor->setPlainText(decoded);
  m_status_label->setText(
      m_status_label->text() +
      HaokeWin::Tr("（已自动以 %1 解码）", " (auto-decoded as %1)").arg(enc));
}

void HaokeCheatImportDialog::OnPasteClipboard()
{
  const QClipboard* cb = QApplication::clipboard();
  if (!cb)
    return;
  const QString clip = cb->text();
  if (clip.trimmed().isEmpty())
  {
    ModalMessageBox::information(this, HaokeWin::Tr("剪贴板为空", "Clipboard Empty"),
                                 HaokeWin::Tr("剪贴板中没有可粘贴的文本。", "No text found in clipboard."));
    return;
  }
  m_editor->setPlainText(clip);
}

void HaokeCheatImportDialog::OnPreviewChanged()
{
  const ParsedCheats parsed = ParseCheatText(m_editor->toPlainText());
  const size_t total = parsed.gecko_codes.size() + parsed.ar_codes.size();
  if (total == 0)
  {
    m_status_label->setText(HaokeWin::Tr("尚未识别到有效的 8 位十六进制金手指代码",
                                         "No valid 8-digit hex cheat codes detected yet"));
    m_import_btn->setEnabled(false);
  }
  else
  {
    m_status_label->setText(
        HaokeWin::Tr("已识别：Gecko %1 条，Action Replay %2 条（共 %3 条）",
                     "Detected: %1 Gecko, %2 Action Replay (%3 total)")
            .arg(parsed.gecko_codes.size())
            .arg(parsed.ar_codes.size())
            .arg(total));
    m_import_btn->setEnabled(!m_game_id.empty());
  }
}

void HaokeCheatImportDialog::OnImportClicked()
{
  if (m_game_id.empty())
    return;

  ParsedCheats parsed = ParseCheatText(m_editor->toPlainText());
  if (parsed.gecko_codes.empty() && parsed.ar_codes.empty())
    return;

  const std::string ini_path =
      std::string(File::GetUserPath(D_GAMESETTINGS_IDX)) + m_game_id + ".ini";
  Common::IniFile local_ini;
  local_ini.Load(ini_path);
  const Common::IniFile default_ini = SConfig::LoadDefaultGameIni(m_game_id, m_game_revision);

  const bool auto_enable = m_enable_imported->isChecked();
  int added_gecko = 0;
  int added_ar = 0;

  if (!parsed.gecko_codes.empty())
  {
    auto existing = Gecko::LoadCodes(default_ini, local_ini);
    for (auto& incoming : parsed.gecko_codes)
    {
      incoming.enabled = auto_enable;
      const bool dup = std::ranges::any_of(existing, [&](const Gecko::GeckoCode& e) {
        return e.name == incoming.name && e.codes.size() == incoming.codes.size();
      });
      if (!dup)
      {
        existing.push_back(std::move(incoming));
        ++added_gecko;
      }
    }
    Gecko::SaveCodes(local_ini, existing);
  }

  if (!parsed.ar_codes.empty())
  {
    auto existing = ActionReplay::LoadCodes(default_ini, local_ini);
    for (auto& incoming : parsed.ar_codes)
    {
      incoming.enabled = auto_enable;
      const bool dup = std::ranges::any_of(existing, [&](const ActionReplay::ARCode& e) {
        return e.name == incoming.name && e.ops.size() == incoming.ops.size();
      });
      if (!dup)
      {
        existing.push_back(std::move(incoming));
        ++added_ar;
      }
    }
    ActionReplay::SaveCodes(&local_ini, existing);
  }

  local_ini.Save(ini_path);

  if (m_enable_global_cheats->isChecked())
  {
    Config::SetBaseOrCurrent(Config::MAIN_ENABLE_CHEATS, true);
    Config::Save();
  }

  m_did_import = true;
  ModalMessageBox::information(
      this, HaokeWin::Tr("金手指导入完成", "Cheats Imported"),
      HaokeWin::Tr("已成功写入：新增 Gecko %1 条，Action Replay %2 条（重复项已自动跳过）。",
                   "Imported %1 Gecko and %2 Action Replay codes (duplicates skipped).")
          .arg(added_gecko)
          .arg(added_ar));
  accept();
}
