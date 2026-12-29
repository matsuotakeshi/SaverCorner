# SaverCorner v0.1.6

Adds optional Windows logon startup registration.

- Register or unregister SaverCorner from the tray menu; registration is off by default.
- Uses the current user's Run registry key without administrator privileges, with the executable's quoted absolute path.
- The check mark indicates registration. Windows Settings can independently disable startup apps.
- Automatic duplicate launches exit silently; existing hot corners, global hotkey, screen saver suppression and recovery watchdog remain unchanged.
- Adds automated command-line and isolated registry registration/removal tests. Updates the user manual, privacy policy and uninstall instructions.

**Before use:** SaverCorner temporarily disables automatic activation of non-secure screen savers. It does not suppress password-protected, policy-managed or unverifiable configurations. The orange tray icon indicates suppression; exit normally to allow restoration and use Windows+L when leaving your computer. Binaries are unsigned.

## 日本語

- トレイメニューから Windows ログオン時の自動起動を登録・解除できるようにしました（初期状態は未登録）。
- 管理者権限不要。設定は現在のユーザーに限定されます。
- チェックマークは登録状態を表示します。Windows のスタートアップ設定による無効化は尊重します。
- 自動起動時の多重起動を防止します。既存のホットコーナー、ホットキー、抑制・復旧機能は維持しています。
- 登録・解除の自動テスト、利用マニュアル、削除手順およびプライバシーポリシーを更新しました。

**ご利用上の注意:** 非保護のスクリーンセーバーの自動起動を一時的に抑制します。パスワード保護や管理者ポリシーのある場合、保護状態を確認できない場合は抑制しません。オレンジ色のアイコンは抑制中を示します。離席時は Windows+L でロックしてください。実行ファイルは未署名です。
