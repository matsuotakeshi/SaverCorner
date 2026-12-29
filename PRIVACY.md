# Privacy policy / プライバシーポリシー

## English

SaverCorner runs locally. The program does not transmit information to other
networked systems, collect telemetry, use analytics, display advertisements,
or check for updates over the network.

- Hot-corner detection reads the current pointer position and monitor bounds.
  The program registers the selected global hotkey; it does not record typed
  text or keep a history of keyboard or pointer input.
- It reads relevant local Windows settings and manages only the temporary
  screen saver activation state and processes it launches.
- User preferences are stored in
  `%LOCALAPPDATA%\SaverCorner\settings.ini`.
- Optional Windows logon startup registration stores the executable's absolute
  path in the current user's Run registry key. Registration is only changed
  through the user's explicit tray-menu action.
- Optional diagnostic mode (`--diagnostic`) appends local timestamps, launch
  decisions, flags and Windows error codes to
  `%LOCALAPPDATA%\SaverCorner\start-diagnostic.log`. It does not log the saver
  path, window titles or key presses. Diagnostic logging is off by default.
  The file is never uploaded by SaverCorner. Remove the argument to disable
  future logging. Review the file before sharing it voluntarily.
- A configured third-party screen saver is a separate program and is subject
  to its own privacy and security behavior. SaverCorner cannot control its
  network activity.

To remove stored preferences and diagnostic data, exit SaverCorner normally
and follow the uninstall instructions in [README.ja.md](README.ja.md) or
[README.md](README.md). The repository, issue tracker and download hosting
are GitHub services and are subject to GitHub's own privacy terms.

Questions or vulnerability reports: [project issues](https://github.com/matsuotakeshi/SaverCorner/issues).
Do not post credentials or personal information in public issues.

## 日本語

SaverCorner自体はローカルで動作し、ネットワーク上の他のシステムに情報を送信しません。
テレメトリー、アクセス解析、広告、オンラインの更新確認は行いません。

- ホットコーナー判定のために現在のマウス座標とモニター範囲を参照し、指定された
  グローバルホットキーを登録します。キー入力の内容や操作履歴は記録しません。
- Windowsの関連設定を参照し、スクリーンセーバーの一時的な起動状態と自ら起動した
  プロセスを管理します。
- 設定は `%LOCALAPPDATA%\SaverCorner\settings.ini` に保存します。
- Windowsログオン時の自動起動は、利用者がトレイメニューで明示的に操作した場合のみ、
  現在のユーザーの Run レジストリキーに実行ファイルの絶対パスを登録・解除します。
- オプションの起動診断（`--diagnostic`）では、`%LOCALAPPDATA%\SaverCorner\start-diagnostic.log`
  にローカル時刻、起動経路、判定値、Windowsエラーコードを追記します。
  スクリーンセーバーのパス、ウィンドウタイトル、キー入力は記録しません。
  標準では無効であり、SaverCornerによる外部送信はありません。共有する場合は内容を確認してください。
- Windowsに設定した第三者製スクリーンセーバーは別のプログラムです。
  その通信やデータ処理はSaverCornerの管理対象外です。

保存データを削除する場合は正常終了後、[削除手順](README.ja.md#アンインストール)に従ってください。
GitHub上のダウンロード・IssueなどにはGitHub自身のプライバシー条件が適用されます。
