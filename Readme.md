# 海豚模拟器（Dolphin Emulator）Windows 浩科优化版 · Corresponding GPL Source

> **正式版公开下载入口 / Official Download Page**: [浩科工具站 · 海豚模拟器详情页](https://www.haoke.org/software/bb2c161d7f24a99c)
>
> 本仓库是 **海豚模拟器 Windows x64 浩科优化版 `2609b-Haoke.1`** 的完整 GPL-2.0-or-later 对应源码仓库，基于上游 [Dolphin Emulator](https://github.com/dolphin-emu/dolphin) `2609b`（提交 `3a5b3743b18da3e8f04cbc44f20dc50fbd3a9ef3`）构建。  
> Android 浩科优化版对应源码见独立仓库：[dolphin-android-haoke](https://github.com/zh1414319052-lgtm/dolphin-android-haoke)。

---

## 中文说明

### 当前正式版本信息（`2609b-Haoke.1`）

- **上游项目**：Dolphin Emulator（[https://dolphin-emu.org/](https://dolphin-emu.org/) / [https://github.com/dolphin-emu/dolphin](https://github.com/dolphin-emu/dolphin)）
- **上游版本**：`2609b`（`3a5b3743b18da3e8f04cbc44f20dc50fbd3a9ef3`，保留上游修订哈希以兼容联机）
- **浩科版本**：`2609b-Haoke.1`（`versionCode = 2609001`）
- **适用系统与架构**：Windows 10 1903 (`10.0.18362`) 及以上，64 位 (`x64`)；支持 D3D11 / D3D12 / Vulkan / OpenGL 图形后端
- **正式安装包**：`海豚模拟器_2609b-Haoke.1_Windows_x64_Setup.exe`（Inno Setup 6 向导安装器，内置 Qt 6.8.3 与 VC++ 14.44 x64 运行库，下载入口见 [浩科工具站详情页](https://www.haoke.org/software/bb2c161d7f24a99c)）
  - 安装包大小：`27,905,096` 字节（约 `26.61 MB`）
  - 安装包 SHA-256：`581f9c12a7f3a05101b2c3b38804fa40cabf303991ec68405141cadb1fa0938c`
  - 内层 `Dolphin.exe` 大小：`22,811,808` 字节，SHA-256：`553a66d2e5cbe318d49e54e077f77bbf162b625c1032a32d1f1aa7898b9b17a9`
- **代码签名身份**：Authenticode SHA-256（带 DigiCert RFC3161 时间戳），发布者 `CN=Haoke Tools (Dolphin Emulator Optimized)`，证书 DER SHA-256 `e18d24158661fce7b2dab6ec2d5c267e73dd08d3734ad01d8463420ca2a190fb`
- **安全共存与数据隔离**：独立 `AppId` 与安装目录，数据默认保存于 `%APPDATA%/Dolphin Emulator Haoke/`，**绝不覆盖官方原版 Dolphin 配置与存档**；同身份覆盖升级与默认卸载均保留用户个人数据。

### Windows 浩科优化版核心功能（全面对齐安卓浩科版）

1. **严格系统首选语言 + 中英文显示名 + 中文游戏名**
   - 仅按 Windows 首选第一语言决定简中或英文（任何 `zh*` 简繁变体统一简体中文与「海豚模拟器」；英文及非中文首选严格英文与 `Dolphin Emulator`，修复原版被次选语言列表带偏的问题）。
   - 中文界面下自动优先显示简体中文 GameTDB 游戏标题；默认开启状态存档与子文件夹 ISO 扫描。
2. **方案 C 2.5D 桌面双主题 + 商免字体 + 2.5D 高分图标**
   - 随包内嵌并加载可商用字体 **Noto Sans SC（SIL OFL 1.1）**；
   - 支持「跟随系统 / 陶瓷浅色 / 钛灰深色」一键切换，默认封面网格收藏台视图，重做空库首次引导卡片与本地化「关于」页（保留上游归属，提供浩科工具站与手动更新检查入口）。
3. **2.5D 主机收藏台顶部栏（`HaokeConsoleBar`）**
   - 带计数的平台筛选胶囊（`全部 / GameCube / Wii / WiiWare`）、库状态筛选（`全部库 / ★收藏 / 最近`）、常驻实时搜索、「▶ 继续存档 / 继续上次游戏」一键继续按钮、网格/列表切换与右键自定义封面（`HaokeCovers`）。
4. **紧凑顶部快捷控制条（`HaokeQuickBar`）+ 6 槽可视化存档墙 + 退出自动存档**
   - 一站集成：`💾 存档墙`、`存(N)`、`读(N)`、`⚡ 加速`（`1.5x / 2x / 3x / MAX` 四档下拉）、`🎬 画质 1x / 2x / 3x`、`🎮 Wii 一键预设`、`📳 摇晃(快捷键)`、`📊 FPS`、`📦 备份`、`📜 金手指`。
   - 2×3 6 槽实景缩略图存档卡片墙 + 槽位 10 退出自动存档（退出时同步等写盘任务锁释放不丢进度）；支持未启动游戏时直接点击卡片冷启动并读档。
5. **Wii 一键控制预设 + 原生 200Hz 摇晃引擎与全局键盘/手柄热键**
   - 支持一键热切换 **横握遥控器 / 直握遥控器 / 双节棍组合 / 经典手柄**（实时写入 `WiimoteNew.ini` 并生效，**不覆盖已有手柄映射**），内置「恢复推荐键鼠默认键位」（含经典手柄键鼠默认方案）。
   - 复用 Dolphin 原生 `InputOverrider` 驱动 Wiimote 1 与 `Nunchuk` 200Hz 往复正弦摇晃引擎，并在原生热键管理器（`选项 → 热键设置 → Wii → Wii 摇晃（马力欧银河旋转）`）新增全局热键（默认 `R` 键，可自由改绑为任意键盘或手柄按键；按住持续摇晃、轻点保底 320ms 脉冲，适配《超级马力欧银河》旋转）。
6. **精简存档与配置 ZIP 备份/恢复 + 中文金手指一键导入**
   - 基于 `minizip-ng` 打包 `Config / GC / Wii/title / StateSaves / GameSettings / HaokeCovers`（跳过缓存与着色器，与安卓浩科版备份结构互通，带双 Pass Zip Slip 防护与体积上限校验）。
   - 支持 `.txt / .ini` 文件或剪贴板导入中文金手指（自动识别 UTF-8 / GB18030 / GBK 与 Gecko / ActionReplay 格式，去重写进 `GameSettings/<GameID>.ini`）。
7. **Haoke Windows v2 Ed25519 签名版本更新通知**
   - 纯本地 C++20 + 内置 `Externals/ed25519` + Windows 原生 `WinHTTP`（强制 HTTPS、禁止 3xx 重定向、无 Cookie/凭据、12 秒超时与大小上限），使用固定受信 Ed25519 公钥 `haoke-updates-000ef7a45a5a58d5` 对原始 payload 字节验签；支持空闲前台静默检查、防抖与有限重试、「忽略此版本 / 稍后提醒 / 浏览器打开浩科下载页」，零遥测、不自动下载或静默安装。

### 从源码构建指南（Windows x64）

- **环境要求**：Visual Studio 2022（MSVC 14.44+）、Windows 11 SDK、CMake 3.25+、Ninja、Inno Setup 6（打包安装器）；初始化上游子模块（含 `Externals/Qt`、`Externals/FFmpeg-bin`、`Externals/wil`、`Externals/zstd` 等）。
- **配置与编译正式版**：
  ```powershell
  cmake -S . -B build-win-formal -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    -DENABLE_TESTS=OFF -DENABLE_NOGUI=OFF -DENABLE_CLI_TOOL=OFF `
    -DHAOKE_WIN_STAGE_FORMAL=ON
  cmake --build build-win-formal --target haoke-update-tests dolphin-emu --parallel
  ```
- **运行更新安全测试**：
  ```powershell
  build-win-formal\Binaries\haoke-update-tests.exe <path-to-server-v2.json> --live
  ```
- **构建正式安装器**：准备实体部署目录（不含 `portable.txt`），使用 Inno Setup 6 编译 `Installer/DolphinHaokeSetup.iss`。

### 验证记录与已知边界

- **自动化测试（`AUTO TESTED`）**：`haoke-update-tests.exe` **33/33 全部通过**（覆盖官方服务器 `server-v2.json` Windows `none`/`published`/`withdrawn` Ed25519 exact-byte 互通夹具、篡改/错证书/跨产品/跨通道/过期/回滚/同 revision 篡改拒绝、防抖/忽略/稍后策略，以及真实 WinHTTP 直连线上 feed 验签）。
- **实机安装与运行验收（`DEVICE TESTED`）**：在 Windows 11 x64 实机验证最终签名 `Setup.exe`：自定义目录静默安装、桌面快捷方式与系统卸载入口注册、正式版冷启动（标题 `海豚模拟器 2609b-Haoke.1`，零崩溃，配置隔离落入 `%APPDATA%/Dolphin Emulator Haoke/`，未触碰官方原版目录）、同身份覆盖升级 100% 保留合成数据、系统卸载入口干净移除程序且保留用户数据。
- **未验证边界**：未在本机放入商业 GameCube/Wii ROM 与外接物理手柄，实际 3D 游戏中各后端画质切换、6 槽存档缩略图实景截取与《超级马力欧银河》实机体感旋转手感需配合合法自备游戏文件体验。

### 许可证与致谢

- 主体代码遵循 **GNU General Public License v2.0 or later（`GPL-2.0-or-later`）**（合并分发兼容 `GPL-3.0`，见 `COPYING` 与 `LICENSES/`）。
- 内嵌商免可变字重字体 **Noto Sans SC** 遵循 **SIL OFL 1.1**（见 `LICENSES/NotoSansSC-OFL.txt`）。
- 版权归属 Dolphin Emulator Project 全体贡献者与 Haoke Tools 社区构建者。本软件不内置任何游戏 ROM 或版权密钥，请仅运行您合法拥有的游戏备份。

---

## English Overview

This repository publishes the complete corresponding **GPL-2.0-or-later** source code for **Dolphin Emulator Windows x64 Haoke Optimized Edition `2609b-Haoke.1`**, built on upstream [Dolphin Emulator](https://github.com/dolphin-emu/dolphin) `2609b` (`3a5b3743b18da3e8f04cbc44f20dc50fbd3a9ef3`).

- **Public Download Page**: [Haoke Tools · Dolphin Emulator](https://www.haoke.org/software/bb2c161d7f24a99c)
- **Formal Installer**: `海豚模拟器_2609b-Haoke.1_Windows_x64_Setup.exe` (`27,905,096` bytes / `26.61 MB`, SHA-256 `581f9c12a7f3a05101b2c3b38804fa40cabf303991ec68405141cadb1fa0938c`, Inno Setup 6, Windows 10 1903+ x64)
- **Inner Signed Binary**: `Dolphin.exe` (`22,811,808` bytes, SHA-256 `553a66d2e5cbe318d49e54e077f77bbf162b625c1032a32d1f1aa7898b9b17a9`)
- **Authenticode Identity**: `CN=Haoke Tools (Dolphin Emulator Optimized)`, SHA-256 timestamped, certificate DER SHA-256 `e18d24158661fce7b2dab6ec2d5c267e73dd08d3734ad01d8463420ca2a190fb`
- **Highlights**: Primary-language-only zh/en UI & localized title, bundled commercial-free Noto Sans SC (SIL OFL 1.1), Scheme C 2.5D Light/Dark console shelf UI, 6-slot visual savestate wall with exit auto-save, one-click Wii control presets (Sideways/Upright/Nunchuk/Classic) + recommended KB/mouse defaults, native 200Hz Wii/Nunchuk shake engine with global keyboard/gamepad hotkey (`R` by default), compact ZIP backup/restore compatible with Android Haoke Edition, Chinese cheats importer (UTF-8/GB18030/GBK), isolated `%APPDATA%/Dolphin Emulator Haoke` user data, and native WinHTTP + Ed25519 signed v2 update notifications (`33/33` automated security & interop tests passing, plus verified install/launch/upgrade/uninstall acceptance).
