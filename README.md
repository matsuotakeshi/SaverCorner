# SaverCorner

An independent Windows 11 x64 screen saver controller inspired by classic hot-corner utilities. Built in C11 with the Win32 API.

Windows 11 64bit 用のスクリーンセーバー制御ユーティリティです。C11 と Win32 API による独立実装です。

> **Before use / ご利用上の注意:** Version 0.1.5 and later temporarily disable automatic activation of non-secure screen savers. Password-protected, policy-managed or unverifiable configurations are not suppressed. The orange tray icon indicates suppression. Exit normally to allow restoration; use Windows+L when leaving your computer.
>
> v0.1.5以降は非保護のスクリーンセーバーの自動起動を一時的に抑制します。パスワード保護・管理者ポリシーがある場合や保護状態を確認できない場合は抑制しません。オレンジ色のアイコンは抑制中を示します。離席時は Windows+L でロックしてください。

## Download / ダウンロード

Download the Windows x64 ZIP from [Releases](https://github.com/matsuotakeshi/SaverCorner/releases), extract it, and run `SaverCorner.exe`.

[リリースページ](https://github.com/matsuotakeshi/SaverCorner/releases) から Windows x64 ZIP をダウンロードし、展開して `SaverCorner.exe` を起動してください。

## License / ライセンス

SaverCorner source and original project assets are released under the
[BSD 2-Clause License](LICENSE) (`BSD-2-Clause`).

## Code signing policy

Binaries currently published on GitHub Releases are unsigned. SignPath
Foundation application preparation is in progress; see
[Code signing policy](CODE_SIGNING.md) and [Privacy policy](PRIVACY.md).

## Features

- Configurable hot corners to inhibit or start the configured screen saver.
- Configurable global hotkey and tray menu.
- Optional per-user Windows logon startup registration from the tray menu (v0.1.6 and later).
- Multi-monitor support.
- Prevents duplicate automatic launches during directly managed screen saver sessions; restores automatic activation afterward.
- Foreground-permission handoff for directly managed screen savers, with optional `--diagnostic` launch logging.
- Since v0.1.7, if Windows denies the foreground handoff, SaverCorner cancels the suspended direct-start process, restores automatic activation, and requests a Windows-managed start instead. It does not bypass Windows security restrictions or guarantee keyboard access for every screen saver.
- Version 0.1.5 and later refuse suppression of password-protected or policy-managed screen
  savers, or when protection cannot be verified. Existing secure saver starts remain Windows-managed.
- Recovery watchdog for temporary settings; two distinct tray icon states.

Default: top-left corner inhibits, one second in the top-right corner starts, and Ctrl+Alt+F12 starts immediately. Configure these from the tray menu. See the [Japanese manual](README.ja.md) for configuration, security behavior and limitations.

To register or unregister automatic launch at Windows logon, toggle the startup registration item in the tray menu. Registration is opt-in, uses the current executable's absolute path, and requires no administrator privileges. The check mark indicates registration, not the separate Windows Startup apps enabled state. Remove any old manual startup shortcut to avoid duplicate launches; if you move the EXE, unregister and register again.

## Uninstall / アンインストール

1. Disable its Windows logon startup registration in the tray menu, if registered.
2. Exit SaverCorner from its tray menu. Wait for its managed saver and watchdog
   processes to exit and confirm Windows' screen saver settings have returned.
3. Remove any SaverCorner shortcut you placed in `shell:startup`.
4. Delete the extracted SaverCorner files.
5. Optionally remove `%LOCALAPPDATA%\SaverCorner` to delete local preferences
   and diagnostic logs. Do not delete other applications' data.

See the [Japanese manual](README.ja.md) for full details.
Previously released ZIPs retain their original behavior.

## Build

Windows with PowerShell and MSYS2 UCRT64 GCC/binutils:

```powershell
.\build.ps1
```

The build generates the icon resources, builds the native Windows x64 executable, and runs the self-tests, including startup registration in an isolated volatile registry key. Use `-SkipRegistryTest` only when the test environment denies registry writes. Use `-Toolchain` if MSYS2 is installed in a different directory. See [README.ja.md](README.ja.md) for full details.

Developers should follow the [coding style](CODING_STYLE.md), adapted from Liner Notes BBS, and run `.\format.ps1 -Check` before committing C changes.
