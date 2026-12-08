; Copyright 2026 Haoke Tools Community Build (based on Dolphin Emulator Project)
; SPDX-License-Identifier: GPL-2.0-or-later
; Maintainable Windows Formal Setup Installer Script for Dolphin Emulator (Haoke Edition)

#ifndef StageDir
  #define StageDir "D:\dolphin_win_formal_stage"
#endif
#ifndef OutputDir
  #define OutputDir "D:\dolphin_win_formal_out"
#endif
#ifndef AppVersionStr
  #define AppVersionStr "2609b-Haoke.1"
#endif

[Setup]
AppId={{B6D9A5E1-4F2C-4E9B-8A1D-7C3F9E2B6A41}}
AppName={cm:AppDisplayName}
AppVersion={#AppVersionStr}
AppVerName={cm:AppDisplayName} {#AppVersionStr}
VersionInfoVersion=2609.0.0.1
VersionInfoCompany=Haoke Tools
VersionInfoDescription=Dolphin Emulator (Haoke Optimized Edition) Setup
VersionInfoProductName=Dolphin Emulator (Haoke Edition)
VersionInfoProductVersion=2609.0.0.1
VersionInfoProductTextVersion={#AppVersionStr}
AppPublisher=Haoke Tools
AppPublisherURL=https://www.haoke.org/software/bb2c161d7f24a99c
AppSupportURL=https://www.haoke.org/software/bb2c161d7f24a99c
AppUpdatesURL=https://www.haoke.org/software/bb2c161d7f24a99c
DefaultDirName={autopf}\Dolphin Emulator Haoke
DefaultGroupName={cm:AppDisplayName}
AllowNoIcons=yes
LicenseFile=..\COPYING
SetupIconFile=DolphinHaoke.ico
UninstallDisplayIcon={app}\Dolphin.exe
UninstallDisplayName={cm:AppDisplayName} ({#AppVersionStr})
OutputDir={#OutputDir}
OutputBaseFilename=海豚模拟器_{#AppVersionStr}_Windows_x64_Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.18362
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
LanguageDetectionMethod=uilanguage
ShowLanguageDialog=no
CloseApplications=yes
RestartApplications=no

[Languages]
; English is first so any non-Chinese primary OS language falls back to English.
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[CustomMessages]
english.AppDisplayName=Dolphin Emulator
english.CreateDesktopIcon=Create a &desktop shortcut
english.LaunchApp=Launch Dolphin Emulator
english.UserDataNotice=Saves and settings are stored in an isolated folder (%APPDATA%\Dolphin Emulator Haoke) and preserved across upgrades and uninstall.
chinesesimplified.AppDisplayName=海豚模拟器
chinesesimplified.CreateDesktopIcon=创建桌面快捷方式(&D)
chinesesimplified.LaunchApp=立即启动海豚模拟器
chinesesimplified.UserDataNotice=配置与存档独立保存在 %APPDATA%\Dolphin Emulator Haoke，不覆盖官方原版；覆盖升级与默认卸载均保留个人存档数据。

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{cm:AppDisplayName}"; Filename: "{app}\Dolphin.exe"; WorkingDir: "{app}"
Name: "{group}\{cm:UninstallProgram,{cm:AppDisplayName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{cm:AppDisplayName}"; Filename: "{app}\Dolphin.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\Dolphin.exe"; Description: "{cm:LaunchApp}"; Flags: nowait postinstall skipifsilent
