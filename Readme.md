# 海豚模拟器 · Windows x64 浩科优化版 2609b-Haoke.2

[浩科工具站软件详情与下载 / Download page](https://www.haoke.org/software/bb2c161d7f24a99c) · [本版源码 / Tagged source](https://github.com/zh1414319052-lgtm/dolphin-windows-haoke/tree/2609b-Haoke.2) · [上游 Dolphin 2609b](https://github.com/dolphin-emu/dolphin/tree/3a5b3743b18da3e8f04cbc44f20dc50fbd3a9ef3)

这是基于 Dolphin Emulator 的社区修改版，由 Dolphin 项目贡献者与浩科版维护者分别维护。此处发布对应源码和构建说明。安装包上架时间以软件详情页为准，游戏文件由使用者合法自备。

Community edition based on [Dolphin Emulator](https://dolphin-emu.org/). This repository contains source and build instructions. Installer availability is managed separately. Bring your own legally obtained games.

| 项目 / Item | 内容 / Value |
| --- | --- |
| 版本 / Version | `2609b-Haoke.2` · 2609002 · 2026-12-20 |
| 系统 / Platform | Windows 10 1903+ / Windows 11, x64 |
| 程序 / Package | `海豚模拟器_2609b-Haoke.2_Windows_x64_Setup.exe` |
| 大小 / Size | 28,004,656 bytes (26.71 MiB) |
| SHA-256 | `0d38d97161bcbb5d3bedfd1a0f1be34cc6945d0864bec81fabc0f5df2d0ba14c` |
| 签名 / Signature | Authenticode SHA-256 · self-signed · RFC 3161 timestamp |
| 证书指纹 / Certificate SHA-256 | `e18d24158661fce7b2dab6ec2d5c267e73dd08d3734ad01d8463420ca2a190fb` |
| 主程序 / Inner Dolphin.exe | 22,908,040 bytes (21.85 MiB) |
| Dolphin.exe SHA-256 | `42a67222823005fc3f755a5e61260d302a96da09f956fbe90348fef44b8ddd7f` |

## Haoke.2 更新

- **双端迁移**。导入前可预览文件、选择类别并检查重名项。恢复可取消，写入失败时回滚。换设备后保留本机游戏目录和设备相关设置。
- **存档**。第 10 槽和退出自动保存独立。覆盖或读取前显示时间和可用的预览图。新预览直接从游戏渲染画面获取。旧存档已有的缩略图保持原样。
- **控制与速度**。在 Wii 预设菜单查看手柄原始输入和端口。关闭快进会回到开启前的模拟速度。
- **版本和帮助**。游戏窗口显示浩科版本，同时保留图形后端和运行信息。关于页可打开当前版本源码及许可证。保留双语游戏库、搜索、主题、Wii 预设、金手指导入和签名更新提示。

安装程序沿用 Haoke.1 的安装身份。默认数据目录为 `%APPDATA%/Dolphin Emulator Haoke`。升级仍使用原配置，卸载保留存档。主程序和安装器均有时间戳，项目自签证书可能被 Windows 标为未知发布者。请核对文件哈希。此构建关闭上游使用统计及自动更新，浩科客户端校验签名提示，安装由用户确认。

## English overview

Haoke.2 separates quick slot 10 from automatic exit states. New previews are captured from the game renderer. Existing thumbnails are preserved. ZIP restores support conflict previews, category selection, cancellation and recovery. Inspect raw controller input from the Wii presets menu and return to the original speed when fast-forward ends. The game window shows the Haoke version and renderer. Existing bilingual library search, themes, cheats and input presets remain available.

Settings and saves live in a dedicated user folder. Upgrading and uninstalling preserve that folder. The application and installer are timestamped with the same self-signed identity as Haoke.1. Windows may show an unknown publisher. Upstream telemetry and automatic updates are disabled. Signed Haoke update notices require a user-initiated installation.

## 双端迁移 / Save transfer

退出游戏后，通过「精简备份」或「备份」导出 ZIP。在目标设备先核对来源、冲突和跳过项。默认保留同名文件。按需勾选快捷档和退出档，旧包没有来源时手动选择导出平台。旧版 Windows 的第 10 槽按快捷档处理。即时档受核心、游戏版本和设置影响，迁移前请先在游戏内正常保存。

| 进度 / State | Android | Windows |
| --- | --- | --- |
| 手动 1–6 / Manual | `.s00`–`.s05` | `.s01`–`.s06` |
| 快捷 10 / Quick | `.s09` | `.s10` |
| 退出自动保存 / Exit | `.haoke_auto.sav` | `.haoke_auto.sav` |

Exit the game before exporting the compact ZIP. Review conflicts on the destination and select the quick and exit states explicitly. Set the source platform for older archives. Use in-game saves as the primary transfer method. Savestates can depend on the game, core revision and settings.

## 从源码构建 / Build from source

在 VS 2022 x64 原生工具命令环境运行 PowerShell。构建使用 MSVC 14.44、Windows SDK、CMake 3.31.6、Ninja、Qt 6.8.3 和 Inno Setup 6。仓库记录 34 个上游子模块版本，请使用 Git 递归检出。GitHub 自动源码压缩包只含主仓库。

Run PowerShell with the x64 Visual Studio environment initialized. Use a short ASCII path. Check out the pinned submodules, including the Qt toolchain. See [the submodule list](.gitmodules) and [upstream dependency licenses](Externals/licenses.md).

```powershell
git clone --branch 2609b-Haoke.2 --recurse-submodules https://github.com/zh1414319052-lgtm/dolphin-windows-haoke.git
Set-Location dolphin-windows-haoke
$env:PATH = "$PWD/Externals/Qt/Qt6.8.3/x64/bin" + [IO.Path]::PathSeparator + $env:PATH
cmake -S . -B build-win -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DHAOKE_WIN_STAGE_FORMAL=ON `
  -DENABLE_AUTOUPDATE=OFF -DENABLE_ANALYTICS=OFF `
  -DENABLE_TESTS=OFF -DENABLE_CLI_TOOL=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build-win --target dolphin-emu haoke-transfer-tests haoke-update-tests --parallel 3
& ./build-win/Binaries/haoke-transfer-tests.exe
& ./build-win/Binaries/haoke-update-tests.exe
```

### 组装安装器 / Installer staging

构建后把可分发文件放入全新的 `stage`，仅放主程序、Qt 依赖和插件、数据、许可、语言目录及获许可的 VC++ x64 运行库。Inno Setup 需有中文简体语言文件。请在打包前签名主程序，打包后再签名安装器。自行构建的程序请使用自己的签名身份。

Use an empty staging directory. The following recipe uses the redistributables from the installed Visual Studio toolchain. Exclude `portable.txt`, unit test executables and user profiles. Sign your own main executable before compiling the installer, then sign the resulting Setup executable separately if distributing a signed build.

```powershell
$bin = Join-Path $PWD 'build-win/Binaries'
$stage = Join-Path $PWD 'stage'
$out = Join-Path $PWD 'packages'
New-Item -ItemType Directory -Path $stage, $out -ErrorAction Stop
foreach ($name in 'Dolphin.exe','COPYING','qt.conf','Qt6Core.dll','Qt6Gui.dll','Qt6Svg.dll','Qt6Widgets.dll','QtPlugins','Licenses','Sys','Languages') {
  Copy-Item -LiteralPath (Join-Path $bin $name) -Destination $stage -Recurse -ErrorAction Stop
}
$crt = Join-Path $env:VCToolsRedistDir 'x64/Microsoft.VC143.CRT'
Get-ChildItem -LiteralPath $crt -Filter '*.dll' | Copy-Item -Destination $stage
# Optional signing of stage/Dolphin.exe with your own identity.
& ISCC.exe "/DStageDir=$stage" "/DOutputDir=$out" Installer/DolphinHaokeSetup.iss
```

## 验证范围 / Verification

Windows 11 x64 实测中文安装向导、选择目录、开始菜单启动、Haoke.1 原位升级、配置和存档保留、Direct3D 11 自制程序读档与卸载。迁移测试通过 16 项，更新测试在附加离线样本下通过 31 项。未测试实体手柄、商业游戏兼容性和 Windows 10 设备。

The installer, Start menu launch, in-place upgrade from Haoke.1, retained settings, homebrew state loading and uninstall were tested on Windows 11 x64. All 16 transfer checks passed. The 31 update checks included a separate offline signed-feed fixture. The standalone executable runs a smaller set without that optional file. Windows 10, physical controllers and commercial games were outside this run.

For the Android ZIP interop test, set `HAOKE_INTEROP_TEST_EXE` to the absolute path of `haoke-transfer-tests.exe` before running the [Android Haoke.8 tests](https://github.com/zh1414319052-lgtm/dolphin-android-haoke/tree/2609b-Haoke.8). Qt is dynamically linked. Qt 6.8.3 source and notices are available via [the Qt archive](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/) and the Qt dependency pinned in this tree.

## 来源与许可 / Attribution and licensing

© 2003–2024+ Dolphin Team. Haoke modifications dated 2026-12-20. Based on [Dolphin 2609b](https://github.com/dolphin-emu/dolphin/commit/3a5b3743b18da3e8f04cbc44f20dc50fbd3a9ef3). This independent community build is unaffiliated with Nintendo and the upstream release team. GameCube and Wii are trademarks of Nintendo.

上游许可和各组件权利以 [COPYING](COPYING)、[LICENSES](LICENSES)、[第三方清单](Externals/licenses.md) 和各文件 SPDX 标记为准。主要源码遵循 [GPL-2.0-or-later](LICENSES/GPL-2.0-or-later.txt)，整个代码库与 GPLv3 兼容。Noto Sans SC 使用 [SIL OFL 1.1](LICENSES/NotoSansSC-OFL.txt)。软件按原样提供，无明示或默示担保。

See [release metadata](docs/HAOKE_WINDOWS_RELEASE_INFO.json) and the files linked above for the upstream notice and individual licenses. Most original code is GPL-2.0-or-later. The aggregate is GPLv3-compatible. Provided as is, without warranty. Public update verification keys are included in the client. Private signing material remains external.
