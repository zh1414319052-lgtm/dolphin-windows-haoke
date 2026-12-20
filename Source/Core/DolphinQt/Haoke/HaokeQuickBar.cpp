// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinQt/Haoke/HaokeQuickBar.h"

#include <QAction>
#include <QComboBox>
#include <QMenu>
#include <QPushButton>
#include <QStyle>

#include "Common/Config/Config.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/System.h"

#include "DolphinQt/Haoke/HaokeWindows.h"
#include "DolphinQt/Settings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QTimer>
#include <QVBoxLayout>

#include "Core/Config/WiimoteSettings.h"
#include "Core/Core.h"
#include "Core/HW/GCPad.h"
#include "Core/HW/SI/SI_Device.h"
#include "Core/HW/Wiimote.h"
#include "InputCommon/ControllerEmu/ControllerEmu.h"
#include "InputCommon/ControllerInterface/ControllerInterface.h"
#include "InputCommon/InputConfig.h"

namespace
{
int InputColumn(const std::string& name, bool desktop)
{
  const QString s = QString::fromStdString(name).toLower();
  if (s.contains(QStringLiteral("gyro")) || s.contains(QStringLiteral("accel")) ||
      s.contains(QStringLiteral("rotation")) || s.contains(QStringLiteral("tilt")) ||
      s.contains(QStringLiteral("pitch")) || s.contains(QStringLiteral("yaw")) ||
      s.startsWith(QStringLiteral("roll")) || s.contains(QStringLiteral(" roll")))
    return 3;
  if (s.contains(QStringLiteral("cursor")) || s.startsWith(QStringLiteral("ir ")) ||
      s.startsWith(QStringLiteral("mouse ")) || s.startsWith(QStringLiteral("relative")) ||
      (desktop && s.contains(QStringLiteral("axis"))))
    return 2;
  if (s.contains(QStringLiteral("axis")) || s.contains(QStringLiteral("stick")) ||
      s.contains(QStringLiteral("trigger")) || s.contains(QStringLiteral("thumb")) ||
      s.startsWith(QStringLiteral("slider")))
    return 1;
  return 0;
}

// Read raw device values. Evaluating user expressions here could toggle a latch or consume
// a one-shot input. Sampling stops when focus leaves the diagnostics dialog.
void TestControllers(QWidget* parent)
{
  using HaokeWin::Tr;
  QDialog dlg(parent);
  dlg.setWindowTitle(Tr("手柄输入测试", "Test Controller Inputs"));
  dlg.setMinimumWidth(446);
  auto* layout = new QVBoxLayout(&dlg);
  layout->setContentsMargins(22, 20, 22, 18);
  layout->setSpacing(12);
  auto* port = new QComboBox(&dlg);
  for (int n = 0; n != 8; ++n)
    port->addItem((n < 4 ? Tr("Wii 遥控器 %1", "Wii Remote %1") :
                           Tr("GameCube 手柄 %1", "GameCube pad %1")).arg(n % 4 + 1));
  if (Core::IsRunning(Core::System::GetInstance()) && !Core::System::GetInstance().IsWii())
    port->setCurrentIndex(4);
  layout->addWidget(port);
  auto* source = new QLabel(&dlg);
  source->setTextFormat(Qt::PlainText);
  source->setWordWrap(true);
  layout->addWidget(source);
  auto* grid = new QGridLayout();
  const std::array labels{Tr("按键", "Buttons"), Tr("摇杆", "Sticks"), Tr("指针", "Pointer"),
                          Tr("姿态", "Motion")};
  std::array<QProgressBar*, 4> bars;
  for (int i = 0; i < 4; ++i)
  {
    grid->addWidget(new QLabel(labels[i], &dlg), i, 0);
    bars[i] = new QProgressBar(&dlg);
    bars[i]->setRange(0, 100);
    bars[i]->setFixedHeight(22);
    grid->addWidget(bars[i], i, 1);
  }
  layout->addLayout(grid);
  auto* hint = new QLabel(
      Tr("先让手柄静止，再按键、推摇杆、移动指针或转动手柄。条形图显示默认输入设备相对静止时的变化。无信号时请检查连接模式和端口绑定。",
         "Start at rest, then press buttons, move the sticks, point or tilt. Each bar shows a "
         "change on the default input device. If there is no signal, check the device mode and port."),
      &dlg);
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
  auto* zero = buttons->addButton(Tr("重新校准零点", "Reset baseline"), QDialogButtonBox::ResetRole);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  layout->addWidget(buttons);

  std::vector<std::pair<int, double>> baseline;
  std::weak_ptr<ciface::Core::Device> previous;
  int previous_port = -1;
  QTimer timer;
  auto poll = [&] {
    if (!dlg.isActiveWindow())
      return;
    const int n = port->currentIndex();
    const int index = n % 4;
    auto* config = n < 4 ? Wiimote::GetConfig() : Pad::GetConfig();
    ciface::Core::DeviceQualifier selected;
    if (config && static_cast<size_t>(index) < config->GetControllerCount())
    {
      const auto lock = ControllerEmu::EmulatedController::GetStateLock();
      if (const auto* controller = config->GetController(index))
        selected = controller->GetDefaultDevice();
    }
    const auto dev = g_controller_interface.FindDevice(selected);
    const bool changed = n != previous_port || dev != previous.lock();
    previous_port = n;
    previous = dev;
    if (changed)
      baseline.clear();
    QString type;
    bool mapped = false;
    if (n < 4)
    {
      const auto mode = Config::Get(Config::GetInfoForWiimoteSource(index));
      mapped = mode == WiimoteSource::Emulated;
      type = mode == WiimoteSource::Emulated ? Tr("模拟遥控器", "Emulated remote") :
             mode == WiimoteSource::Real ? Tr("真实遥控器", "Real remote") :
                                            Tr("端口已关闭", "Port disabled");
    }
    else
    {
      const auto mode = Config::Get(Config::GetInfoForSIDevice(index));
      mapped = mode == SerialInterface::SIDEVICE_GC_CONTROLLER;
      type = mode == SerialInterface::SIDEVICE_NONE ? Tr("端口已关闭", "Port disabled") :
             mode == SerialInterface::SIDEVICE_GC_CONTROLLER ? Tr("标准手柄", "Standard controller") :
                 Tr("其他 GC 设备", "Other GC device");
    }
    const auto id = QString::fromStdString(selected.ToString());
    source->setText(QStringLiteral("%1  ·  %2\n%3")
                        .arg(type, !mapped ? Tr("未使用模拟输入", "Emulated input inactive") :
                              dev ? Tr("已连接", "Connected") : Tr("无默认输入", "Unavailable"),
                             id.isEmpty() ? Tr("尚未选择默认设备", "No default device") : id));
    std::array<int, 4> values{};
    std::array<bool, 4> present{};
    if (dev && mapped)
    {
      if (!Core::IsRunning(Core::System::GetInstance()))
        g_controller_interface.UpdateInput();
      const auto& inputs = dev->Inputs();
      if (inputs.size() != baseline.size())
      {
        baseline.clear();
        const bool desktop = id.contains(QStringLiteral("Keyboard Mouse"), Qt::CaseInsensitive);
        for (auto* input : inputs)
          baseline.emplace_back(InputColumn(input->GetName(), desktop), input->GetState());
      }
      for (size_t i = 0; i < baseline.size(); ++i)
      {
        const auto [group, rest] = baseline[i];
        present[group] = true;
        const double delta = std::abs(inputs[i]->GetState() - rest);
        if (std::isfinite(delta))
          values[group] = std::max(values[group], static_cast<int>(std::min(1.0, delta) * 100));
      }
    }
    for (int i = 0; i < 4; ++i)
    {
      bars[i]->setValue(values[i]);
      bars[i]->setFormat(present[i] ? QStringLiteral("%p%") : Tr("无此输入", "Unavailable"));
    }
  };
  QObject::connect(zero, &QPushButton::clicked, &dlg, [&] { baseline.clear(); });
  QObject::connect(&timer, &QTimer::timeout, &dlg, poll);
  timer.start(60);
  dlg.exec();
}
}  // namespace

HaokeQuickBar::HaokeQuickBar(QWidget* parent) : QToolBar(parent)
{
  setObjectName(QStringLiteral("haoke_quick_toolbar"));
  setWindowTitle(HaokeWin::Tr("浩科快捷工具栏", "Haoke Quick Bar"));
  setMovable(!Settings::Instance().AreWidgetsLocked());
  setFloatable(false);

  m_btn_wall = MakeBtn(HaokeWin::Tr("💾 存档墙", "💾 States"));
  m_btn_wall->setToolTip(
      HaokeWin::Tr("打开 6 槽可视化即时存档卡片墙与退出自动存档设置",
                   "Open 6-slot visual savestate wall & exit auto-save settings"));
  connect(m_btn_wall, &QPushButton::clicked, this, &HaokeQuickBar::SaveStatesWallClicked);
  addWidget(m_btn_wall);

  m_btn_qsave = MakeBtn(HaokeWin::Tr("存", "Save"));
  m_btn_qsave->setToolTip(HaokeWin::Tr("快速保存到当前快捷槽位", "Quick save to active quick slot"));
  connect(m_btn_qsave, &QPushButton::clicked, this, &HaokeQuickBar::QuickSaveClicked);
  addWidget(m_btn_qsave);

  m_btn_qload = MakeBtn(HaokeWin::Tr("读", "Load"));
  m_btn_qload->setToolTip(HaokeWin::Tr("从当前快捷槽位快速读档", "Quick load from active quick slot"));
  connect(m_btn_qload, &QPushButton::clicked, this, &HaokeQuickBar::QuickLoadClicked);
  addWidget(m_btn_qload);

  addSeparator();

  m_btn_ff = MakeBtn(HaokeWin::Tr("⚡ 2x", "⚡ 2x"), true);
  m_btn_ff->setToolTip(HaokeWin::Tr("快进 / 加速 / 倍速，关闭后恢复原速", "Toggle fast-forward speed"));
  connect(m_btn_ff, &QPushButton::clicked, this, [this](bool checked) {
    m_ff_active = checked;
    m_btn_ff->setProperty("haokeRole", checked ? QStringLiteral("cyanActive") : QStringLiteral("pill"));
    m_btn_ff->style()->unpolish(m_btn_ff);
    m_btn_ff->style()->polish(m_btn_ff);
    emit FastForwardToggled(checked);
  });
  addWidget(m_btn_ff);

  m_speed_combo = new QComboBox(this);
  m_speed_combo->setFixedHeight(27);
  m_speed_combo->setFixedWidth(68);
  m_speed_combo->addItem(QStringLiteral("1.5x"), 1.5f);
  m_speed_combo->addItem(QStringLiteral("2x"), 2.0f);
  m_speed_combo->addItem(QStringLiteral("3x"), 3.0f);
  m_speed_combo->addItem(QStringLiteral("MAX"), 0.0f);
  m_speed_combo->setToolTip(
      HaokeWin::Tr("设置加速目标倍率（1.5x / 2x / 3x / MAX 不限速）",
                   "Select fast-forward multiplier (1.5x / 2x / 3x / MAX unlimited)"));
  connect(m_speed_combo, &QComboBox::currentIndexChanged, this, [this](int idx) {
    const float spd = m_speed_combo->itemData(idx).toFloat();
    HaokeWin::SetFastForwardSpeed(spd);
    emit FastForwardSpeedChanged(spd);
    SyncVisualState();
  });
  addWidget(m_speed_combo);

  m_btn_res = MakeBtn(HaokeWin::Tr("🎬 1x", "🎬 1x"));
  m_btn_res->setToolTip(HaokeWin::Tr("一键循环切换内部分辨率（1x / 2x / 3x）",
                                     "Cycle internal resolution (1x / 2x / 3x)"));
  connect(m_btn_res, &QPushButton::clicked, this, &HaokeQuickBar::ResolutionCycleClicked);
  addWidget(m_btn_res);

  addSeparator();

  // Wii One-Click Control Preset dropdown (Sideways / Upright / Nunchuk / Classic + Hotkey entry)
  m_btn_wii_preset = MakeBtn(HaokeWin::Tr("🎮 双节棍", "🎮 Nunchuk"));
  m_btn_wii_preset->setStyleSheet(QStringLiteral("QPushButton { padding-right: 18px; }"));
  m_btn_wii_preset->setToolTip(
      HaokeWin::Tr("一键切换 Wii 手柄预设（横握 / 直握 / 双节棍 / 经典手柄），不丢失已有键位",
                   "One-click Wii control preset (Sideways / Upright / Nunchuk / Classic), preserving bindings"));
  m_wii_preset_menu = new QMenu(m_btn_wii_preset);
  connect(m_wii_preset_menu, &QMenu::aboutToShow, this, &HaokeQuickBar::RebuildWiiPresetMenu);
  m_btn_wii_preset->setMenu(m_wii_preset_menu);
  addWidget(m_btn_wii_preset);

  m_btn_shake = MakeBtn(HaokeWin::Tr("📳 摇晃", "📳 Shake"));
  connect(m_btn_shake, &QPushButton::pressed, this, &HaokeQuickBar::WiiShakePressed);
  connect(m_btn_shake, &QPushButton::released, this, &HaokeQuickBar::WiiShakeReleased);
  addWidget(m_btn_shake);

  m_btn_fps = MakeBtn(QStringLiteral("📊 FPS"), true);
  m_btn_fps->setToolTip(HaokeWin::Tr("显示/隐藏游戏画面帧率与速度统计",
                                     "Toggle in-game FPS & speed HUD"));
  connect(m_btn_fps, &QPushButton::clicked, this, &HaokeQuickBar::FpsToggleClicked);
  addWidget(m_btn_fps);

  addSeparator();

  m_btn_backup = MakeBtn(HaokeWin::Tr("📦 备份", "📦 Backup"));
  m_btn_backup->setToolTip(
      HaokeWin::Tr("一键导出/恢复存档与配置精简 ZIP（跳过缓存，兼容手机版备份）",
                   "Export/restore compact saves & config ZIP (skips caches, compatible with Android Haoke backup)"));
  connect(m_btn_backup, &QPushButton::clicked, this, &HaokeQuickBar::BackupRestoreClicked);
  addWidget(m_btn_backup);

  m_btn_cheats = MakeBtn(HaokeWin::Tr("📜 金手指", "📜 Cheats"));
  m_btn_cheats->setToolTip(
      HaokeWin::Tr("从 .txt/.ini 文件或剪贴板导入中文金手指（自动识别 UTF-8 / GB18030 / GBK）",
                   "Import Chinese cheats from .txt/.ini or clipboard (auto UTF-8/GB18030/GBK)"));
  connect(m_btn_cheats, &QPushButton::clicked, this, &HaokeQuickBar::CheatImportClicked);
  addWidget(m_btn_cheats);

  connect(&Settings::Instance(), &Settings::WidgetLockChanged, this,
          [this](bool locked) { setMovable(!locked); });
  connect(&Settings::Instance(), &Settings::ConfigChanged, this, &HaokeQuickBar::SyncVisualState);

  SyncVisualState();
  UpdateEmulationState(Core::GetState(Core::System::GetInstance()));
}

QPushButton* HaokeQuickBar::MakeBtn(const QString& text, bool checkable)
{
  auto* btn = new QPushButton(text, this);
  btn->setCheckable(checkable);
  btn->setProperty("haokeRole", QStringLiteral("pill"));
  btn->setFixedHeight(27);
  btn->setCursor(Qt::PointingHandCursor);
  return btn;
}

void HaokeQuickBar::RebuildWiiPresetMenu()
{
  m_wii_preset_menu->clear();
  const auto current = HaokeWin::GetCurrentWiiPreset();

  const HaokeWin::WiiControlPreset presets[] = {
      HaokeWin::WiiControlPreset::Sideways,
      HaokeWin::WiiControlPreset::Upright,
      HaokeWin::WiiControlPreset::Nunchuk,
      HaokeWin::WiiControlPreset::Classic,
  };

  for (const auto preset : presets)
  {
    QAction* act = m_wii_preset_menu->addAction(HaokeWin::GetWiiPresetDescription(preset));
    act->setCheckable(true);
    act->setChecked(preset == current);
    connect(act, &QAction::triggered, this,
            [this, preset] { emit WiiPresetSelected(preset, false); });
  }

  m_wii_preset_menu->addSeparator();

  QAction* reset_kb = m_wii_preset_menu->addAction(
      HaokeWin::Tr("⌨️ 为当前方案恢复推荐键鼠默认键位",
                   "⌨️ Restore Recommended KB/Mouse Defaults"));
  connect(reset_kb, &QAction::triggered, this, [this] {
    emit WiiPresetSelected(HaokeWin::GetCurrentWiiPreset(), true);
  });

  const QString shake_key = HaokeWin::GetWiiShakeHotkeyShortLabel();
  const QString hotkey_label =
      shake_key.isEmpty()
          ? HaokeWin::Tr("📳 自定义 Wii 摇晃快捷键（键盘 / 手柄）...",
                         "📳 Bind Wii Shake Hotkey (Keyboard / Gamepad)...")
          : HaokeWin::Tr("📳 自定义 Wii 摇晃快捷键（当前：%1）...",
                         "📳 Bind Wii Shake Hotkey (Current: %1)...")
                .arg(shake_key);
  QAction* bind_shake = m_wii_preset_menu->addAction(hotkey_label);
  connect(bind_shake, &QAction::triggered, this, &HaokeQuickBar::ConfigureHotkeysClicked);

  auto* probe = m_wii_preset_menu->addAction(HaokeWin::Tr("手柄输入测试…", "Test Controller Inputs…"));
  connect(probe, &QAction::triggered, this, [this] { TestControllers(this); });

  QAction* open_ctrl = m_wii_preset_menu->addAction(
      HaokeWin::Tr("🎛️ 打开详细控制器设置...", "🎛️ Open Full Controller Settings..."));
  connect(open_ctrl, &QAction::triggered, this, &HaokeQuickBar::ConfigureControllersClicked);
}

void HaokeQuickBar::UpdateEmulationState(Core::State state)
{
  const bool running = state != Core::State::Uninitialized;
  m_btn_qsave->setEnabled(running);
  m_btn_qload->setEnabled(running);
  m_btn_ff->setEnabled(running);
  m_btn_shake->setEnabled(running);
  if (!running && m_ff_active)
  {
    m_ff_active = false;
    m_btn_ff->setChecked(false);
    m_btn_ff->setProperty("haokeRole", QStringLiteral("pill"));
    m_btn_ff->style()->unpolish(m_btn_ff);
    m_btn_ff->style()->polish(m_btn_ff);
  }
  SyncVisualState();
}

void HaokeQuickBar::SyncVisualState()
{
  const int quick_slot = HaokeWin::GetQuickStateSlot();
  m_btn_qsave->setText(HaokeWin::Tr("存(%1)", "Save(%1)").arg(quick_slot));
  m_btn_qload->setText(HaokeWin::Tr("读(%1)", "Load(%1)").arg(quick_slot));

  const float ff_spd = HaokeWin::GetFastForwardSpeed();
  const int idx = m_speed_combo->findData(ff_spd);
  if (idx >= 0 && m_speed_combo->currentIndex() != idx)
  {
    QSignalBlocker block(m_speed_combo);
    m_speed_combo->setCurrentIndex(idx);
  }
  m_btn_ff->setText(QStringLiteral("⚡ %1").arg(HaokeWin::FormatSpeedShort(ff_spd)));

  const int efb = Config::Get(Config::GFX_EFB_SCALE);
  QString res_str;
  if (efb == 0)
    res_str = HaokeWin::Tr("自动", "Auto");
  else
    res_str = QStringLiteral("%1x").arg(efb);
  m_btn_res->setText(HaokeWin::Tr("🎬 %1", "🎬 %1").arg(res_str));

  const auto preset = HaokeWin::GetCurrentWiiPreset();
  m_btn_wii_preset->setText(
      QStringLiteral("🎮 %1").arg(HaokeWin::GetWiiPresetShortLabel(preset)));

  const QString shake_key = HaokeWin::GetWiiShakeHotkeyShortLabel();
  if (shake_key.isEmpty())
  {
    m_btn_shake->setText(HaokeWin::Tr("📳 摇晃", "📳 Shake"));
    m_btn_shake->setToolTip(
        HaokeWin::Tr("按住持续 200Hz 原生 Wii/Nunchuk 摇晃（轻点保底 320ms）；可在「选项 → 热键设置 → Wii」绑定键盘或手柄快捷键",
                     "Hold for continuous 200Hz native Wii/Nunchuk shake (320ms min pulse); bind keyboard/gamepad hotkey in Options → Hotkey Settings → Wii"));
  }
  else
  {
    m_btn_shake->setText(HaokeWin::Tr("📳 摇晃(%1)", "📳 Shake(%1)").arg(shake_key));
    m_btn_shake->setToolTip(
        HaokeWin::Tr("按住持续 200Hz 原生 Wii/Nunchuk 摇晃（轻点保底 320ms，适配马力欧银河旋转）\n当前全局快捷键：%1（可在「选项 → 热键设置 → Wii」改为任意键盘或手柄键）",
                     "Hold for 200Hz native Wii/Nunchuk shake (320ms min pulse; ideal for Mario Galaxy)\nCurrent global hotkey: %1 (rebind to keyboard/gamepad in Options → Hotkey Settings → Wii)")
            .arg(shake_key));
  }

  const bool fps_on = Config::Get(Config::GFX_SHOW_FPS);
  if (m_btn_fps->isChecked() != fps_on)
  {
    QSignalBlocker block(m_btn_fps);
    m_btn_fps->setChecked(fps_on);
  }
}
