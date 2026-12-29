# Code signing policy / コード署名ポリシー

## Status

SaverCorner is preparing an application to SignPath Foundation. It has not
been accepted and currently published executables are unsigned. No
endorsement or signing certificate from SignPath Foundation is claimed.

The repository is licensed under the [BSD 2-Clause License](LICENSE).
We intend to use the free Open Source signing service only if approved and
will update this policy with the required provider attribution after acceptance.

## Roles and controls

| Role | Responsible party |
| --- | --- |
| Maintainer / committer | [matsuotakeshi](https://github.com/matsuotakeshi) |
| Reviewer | Repository maintainer |
| Release and signing approver | Repository maintainer |

The maintainer is responsible for reviewing changes to source, resources,
build scripts and GitHub Actions workflows, including third-party pull requests.
GitHub and SignPath account access must use multi-factor authentication.
Only approved release builds from the canonical repository and its main
branch may be submitted. Each release signing request must be manually
approved by the designated maintainer. Signing credentials must not be
checked into the repository.

We will sign only SaverCorner's own executable built from the reviewed,
public source commit using the trusted GitHub Actions build. No prebuilt
third-party executables or separately configured screen savers may be signed
under this project's signing identity.

The executable's ProductName and FileVersion/ProductVersion must match
SaverCorner and the release version. After acceptance, release automation
must require successful signing and signature verification before publishing
a signed release. Until then, downloads remain explicitly unsigned.

See the [privacy policy](PRIVACY.md) and [application checklist](https://github.com/matsuotakeshi/SaverCorner/blob/main/SIGNPATH_APPLICATION.md).
Report concerns via the [project issue tracker](https://github.com/matsuotakeshi/SaverCorner/issues)
without disclosing sensitive information publicly.

## 日本語

SignPath Foundationへの申請準備中です。採択や署名証明書の取得はまだ行っていません。
現在公開中のバイナリは未署名です。

リポジトリ管理者がソース・リソース・ビルドスクリプト・CI設定のレビューと、
リリースごとの署名申請の手動承認を担当する方針です。
承認後は、公式リポジトリのmainブランチから検証可能なCIで生成した
SaverCorner自身のバイナリのみを署名し、署名を検証してから公開します。
他者のスクリーンセーバーには署名しません。
