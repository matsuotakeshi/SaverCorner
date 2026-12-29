# SaverCorner

An independent Windows 11 x64 screen saver controller inspired by classic hot-corner utilities. Built in C11 with the Win32 API.

Windows 11 64bit 用のスクリーンセーバー制御ユーティリティです。C11 と Win32 API による独立実装です。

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
- Multi-monitor support.
- Prevents duplicate automatic launches during directly managed screen saver sessions; restores automatic activation afterward.
- Foreground-permission handoff for directly managed screen savers, with optional `--diagnostic` launch logging.
- The development version refuses suppression of password-protected or policy-managed screen
  savers, or when protection cannot be verified. Existing secure saver starts remain Windows-managed.
- Recovery watchdog for temporary settings; two distinct tray icon states.

Default: top-left corner inhibits, one second in the top-right corner starts, and Ctrl+Alt+F12 starts immediately. Configure these from the tray menu. See the [Japanese manual](README.ja.md) for configuration, security behavior and limitations.

## Uninstall / アンインストール

1. Exit SaverCorner from its tray menu. Wait for its managed saver and watchdog
   processes to exit and confirm Windows' screen saver settings have returned.
2. Remove any SaverCorner shortcut you placed in `shell:startup`.
3. Delete the extracted SaverCorner files.
4. Optionally remove `%LOCALAPPDATA%\SaverCorner` to delete local preferences
   and diagnostic logs. Do not delete other applications' data.

The development version displays a one-time acknowledgement of temporary
setting changes before enabling its controller. See the [Japanese manual](README.ja.md)
for full details. Previously released ZIPs retain their original behavior.

## Build

Windows with PowerShell and MSYS2 UCRT64 GCC/binutils:

```powershell
.\build.ps1
```

The build generates the icon resources, builds the native Windows x64 executable, and runs the self-test. Use `-Toolchain` if MSYS2 is installed in a different directory. See [README.ja.md](README.ja.md) for full details.

Developers should follow the [coding style](CODING_STYLE.md), adapted from Liner Notes BBS, and run `.\format.ps1 -Check` before committing C changes.
