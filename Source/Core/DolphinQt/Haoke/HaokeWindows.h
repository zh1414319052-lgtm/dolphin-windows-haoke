// Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QPalette>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <string>

#include "DiscIO/Enums.h"

namespace HaokeWin
{

// Stage & version identity (QA by default; define HAOKE_WIN_STAGE_FORMAL=1 for formal stage).
inline constexpr const char* UPSTREAM_VERSION = "2609b";
inline constexpr int HAOKE_WIN_BUILD = 2;
inline constexpr std::int64_t HAOKE_WIN_VERSION_CODE = 2609002;
#if defined(HAOKE_WIN_STAGE_FORMAL) && HAOKE_WIN_STAGE_FORMAL
inline constexpr bool IS_QA_BUILD = false;
inline constexpr const char* HAOKE_VERSION_STR = "2609b-Haoke.2";
#else
inline constexpr bool IS_QA_BUILD = true;
inline constexpr const char* HAOKE_VERSION_STR = "2609b-Haoke.2-QA";
#endif

inline constexpr const char* HAOKE_SITE_URL = "https://haoke.org";
// Font license metadata: Noto Sans SC (SIL OFL 1.1, commercial-use free)
inline constexpr const char* BUNDLED_FONT_REL_PATH = "Fonts/NotoSansSC-VF.ttf";

enum class ThemeMode : int
{
  FollowSystem = 0,
  LightCeramic = 1,
  DarkTitanium = 2,
};

// --- Mandatory First Step: System Primary Language (only the 1st system UI language decides) ---
// Returns true iff the resolved primary UI language is any Chinese variant (zh*).
// Any English or non-zh first language strictly resolves to English (false), ignoring fallback zh*.
bool ResolveIsChinesePrimaryLanguage(const QStringList& ui_languages);
bool IsChineseUI();
void SetResolvedChineseUI(bool is_chinese);
QString Tr(const char* zh_utf8, const char* en_utf8);
QString GetAppDisplayName();
QString GetMainWindowTitle();
DiscIO::Language GetPreferredGameTitleLanguage();

// --- Commercial-free bundled font (Noto Sans SC, SIL OFL 1.1) ---
void InstallBundledFont();

// --- Scheme C 2.5D Classic Console Desktop Theme ---
ThemeMode GetThemeMode();
void SetThemeMode(ThemeMode mode);
ThemeMode CycleThemeMode();
bool IsEffectiveDarkTheme();
QPalette BuildSchemeCPalette(bool dark);
QString BuildSchemeCStyleSheet(bool dark);

// --- Haoke Library Store (Favorites, Recents, Custom Covers, SaveState Thumbs, Quick Controls) ---
bool IsFavorite(const QString& game_id);
void SetFavorite(const QString& game_id, bool favorite);
bool ToggleFavorite(const QString& game_id);

void RecordRecentGame(const QString& game_id, const QString& file_path, const QString& display_title);
QStringList GetRecentGameIds();
QString GetLastPlayedGameId();
QString GetLastPlayedGamePath();
QString GetLastPlayedGameTitle();

QString GetCustomCoversDir();
QString GetCustomCoverPath(const QString& game_id);
bool HasCustomCover(const QString& game_id);
bool SaveCustomCover(const QString& game_id, const QString& source_image_path);
bool RemoveCustomCover(const QString& game_id);

// Slot 0 is an internal sentinel for the independent exit save. Never pass it to State::Save/Load.
inline constexpr int EXIT_SLOT = 0;
QString GetSaveStateThumbsDir();
QString GetSaveStateThumbPath(const QString& game_id, int slot);
QString GetSaveStateSlotPath(const QString& game_id, int slot);
bool HasSaveStateSlot(const QString& game_id, int slot);
int GetResumeSlot(const QString& game_id);

bool IsAutoSaveOnExitEnabled();
void SetAutoSaveOnExitEnabled(bool enabled);

int GetQuickStateSlot();
void SetQuickStateSlot(int slot);

// Fast-forward speed multiplier: 1.5f, 2.0f, 3.0f, or 0.0f (MAX / unlimited).
float NormalizeFastForwardSpeed(float speed);
float GetFastForwardSpeed();
void SetFastForwardSpeed(float speed);
QString FormatSpeedShort(float speed);

// --- Native 200Hz Wii Shake Engine Bridge (InputOverrider -> WiimoteEmu/Nunchuk EmulateShake) ---
void EnsureWiiShakeOverrideInstalled(bool force_reinstall = false);
void SetWiiShakeActive(bool active);
void TriggerWiiShakePulse(int min_duration_ms = 320);
bool IsWiiShakeActive();
QString GetWiiShakeHotkeyShortLabel();

// --- Wii One-Click Control Presets (Sideways / Upright / Nunchuk / Classic) ---
enum class WiiControlPreset : int
{
  Sideways = 0,
  Upright = 1,
  Nunchuk = 2,
  Classic = 3,
};

WiiControlPreset GetCurrentWiiPreset();
QString GetWiiPresetShortLabel(WiiControlPreset preset);
QString GetWiiPresetDescription(WiiControlPreset preset);
bool ApplyWiiPreset(WiiControlPreset preset, bool reset_kb_mouse_defaults = false);

}  // namespace HaokeWin
