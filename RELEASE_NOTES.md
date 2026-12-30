# SaverCorner v0.1.7

Fixes intermittent loss of keyboard input in screen savers started from a hot corner when Windows denies foreground permission.

- Keeps the existing directly managed launch when the foreground permission handoff succeeds.
- If Windows refuses the handoff, cancels the suspended child and confirms its termination before restoring automatic activation and requesting a Windows-managed screen saver start.
- Avoids an additional launch when a saver is already running; aborts fallback if its running state cannot be verified or automatic activation is disabled.
- Adds regression tests for permission grant/denial, suspended-child termination, and the system-start decision. Optional diagnostic logging records the start trigger and fallback outcome; logging remains off by default.
- The Windows 11 prototype was verified by the maintainer with repeated hot-corner starts of RetroNativeSaver: keyboard controls worked and no duplicate launches were observed. Results may vary with the installed screen saver and Windows security settings.

**Before use:** SaverCorner temporarily disables automatic activation of non-secure screen savers. It does not suppress password-protected, policy-managed or unverifiable configurations. The orange tray icon indicates suppression; exit normally to allow restoration and use Windows+L when leaving your computer. Binaries are unsigned.

## 日本語

- コーナー起動時に Windows がフォアグラウンド権限の付与を拒否し、スクリーンセーバーのキー操作が効かなくなる問題に対応しました。
- 権限付与が成功した場合は従来の直接起動、拒否された場合は直接起動用プロセスを実行開始前に終了し、終了確認後に Windows 標準起動へ切り替えます。
- Windows が既に実行中のセーバーを検出した場合は追加起動しません。実行状態を確認できない場合や自動起動が元々無効な場合は切り替えによる起動を中止します。
- 権限付与の成功・拒否、子プロセスの終了確認、標準起動への分岐に関する回帰テストを追加しました。起動診断は `--diagnostic` 指定時のみ有効です。
- Windows 11 上の RetroNativeSaver を使用した試作版の実機確認では、コーナーからの繰り返し起動時にキー操作が動作し、多重起動も発生しませんでした。動作は対象セーバーと Windows の設定に依存します。

**ご利用上の注意:** 非保護のスクリーンセーバーの自動起動を一時的に抑制します。パスワード保護や管理者ポリシーのある場合、保護状態を確認できない場合は抑制しません。オレンジ色のアイコンは抑制状態を示します。離席時は Windows+L でロックしてください。実行ファイルは未署名です。
