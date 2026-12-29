# SaverCorner v0.1.4

Improves keyboard focus when directly launching a managed screen saver,
including interactive controls in RetroNativeSaver.

- Requests foreground permission for the child before resuming it.
  Respects Windows' refusal and does not override foreground-lock settings.
- Adds optional `--diagnostic` launch logging at
  `%LOCALAPPDATA%\SaverCorner\start-diagnostic.log`.
- Retains Windows-managed activation for secure or policy-controlled screen
  savers and existing duplicate-launch prevention.
- Expands launch-route self-tests and uploads a Windows test executable in CI.

SaverCorner 経由で起動した RetroNativeSaver のキー操作が効かない問題に対応しました。
起動経路とフォアグラウンド権限の診断ログを追加しました。
実行ファイルは未署名です。
