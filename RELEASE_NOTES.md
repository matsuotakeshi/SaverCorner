# SaverCorner v0.1.3

Fixes the start-corner handoff: when the dwell timer starts a managed screen
saver, the same timer tick no longer restores Windows automatic activation.
The suppression stays owned by the managed saver session until it ends.
System-managed starts also skip ordinary corner suppression in the launch tick.

- Regression tests cover successful managed starts, system-managed starts,
  failed start requests, and the dwell boundary.
- Applies the Liner Notes BBS coding conventions and adds format/build CI.

起動コーナーによる強制起動の直後、同じタイマー処理内で Windows の自動起動抑制が一時的に解除される経路を修正しました。実行ファイルは未署名です。
