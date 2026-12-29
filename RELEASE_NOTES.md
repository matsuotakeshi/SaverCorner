# SaverCorner v0.1.5

This release adopts the BSD 2-Clause license and prepares the project for an
application to SignPath Foundation.

- Refuses suppression if screen saver password protection or an administrator
  policy is enabled, or protection cannot be verified. Rechecks protection
  while suppression is active and attempts to restore the original setting
  when necessary.
- Retains normal non-secure hot-corner operation, foreground handoff,
  duplicate-launch prevention and the recovery watchdog.
- No first-run confirmation dialog; warnings are available in the README,
  manual, and user-opened About dialog.
- Adds the license, privacy policy, signing policy and uninstall instructions.
  The unsigned Windows x64 ZIP includes LICENSE and the relevant documentation.

**Before use:** SaverCorner temporarily disables automatic activation of
non-secure screen savers. The orange tray icon indicates suppression; exit
normally to allow restoration. Use Windows+L when leaving your computer.
See the [manual](https://github.com/matsuotakeshi/SaverCorner/blob/v0.1.5/README.ja.md)
and [code signing policy](https://github.com/matsuotakeshi/SaverCorner/blob/v0.1.5/CODE_SIGNING.md).

## 日本語

- BSD 2-Clause ライセンスを採用しました。
- パスワード保護・管理者ポリシー・保護状態不明時の抑制を拒否し、抑制中の保護状態を再確認します。
- 初回起動時の確認ダイアログは表示しません。
- プライバシーポリシー、コード署名ポリシー、削除手順を整備しました。

**ご利用上の注意:** 非保護のスクリーンセーバーの自動起動を一時的に抑制します。
オレンジ色のアイコンは抑制中を示します。離席時は Windows+L でロックしてください。

SignPath Foundation は申請準備段階で、実行ファイルは未署名です。
