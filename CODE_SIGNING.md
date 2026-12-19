# Code signing policy

**签名状态**　Skydive Speech for Windows 的 [v0.1.0](https://github.com/xuc225404-cell/SkydiveSpeechWindows/releases/tag/v0.1.0) 未签名。项目尚未获得 SignPath Foundation 的签名批准。当前自动构建只生成未签名的测试包，正式版本请从 [GitHub Releases](https://github.com/xuc225404-cell/SkydiveSpeechWindows/releases) 下载。

**Signing status**　No SignPath Foundation approval or signed release has been issued for this project. The following credit applies only to future releases explicitly marked as signed under the Foundation program.

> Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org/).

## Roles and review

This project has one maintainer. The roles below describe who is responsible under this policy. The signing role takes effect only after enrollment.

| Role | Member | Responsibility |
| --- | --- | --- |
| Author / committer | [@xuc225404-cell](https://github.com/xuc225404-cell) | Maintain the source, build scripts and workflow. |
| Reviewer | [@xuc225404-cell](https://github.com/xuc225404-cell) | Review every change from a non-committer before merging it, including changes to the build. |
| Signing approver | [@xuc225404-cell](https://github.com/xuc225404-cell) | Check the release commit, build and test results, then manually approve each signing request. |

All team members must use multifactor authentication for both GitHub and SignPath before participating in signing. The [Foundation conditions](https://signpath.org/terms) apply.

## Release checks

1. Build from reviewed source in this [public repository](https://github.com/xuc225404-cell/SkydiveSpeechWindows) on a standard GitHub-hosted Windows runner. The [workflow](.github/workflows/windows.yml) runs core tests and checks the ZIP contents against the build. It has no signing credentials or release publishing permission.
2. Only a reviewed version tag from `main` may be submitted for signing. Check its commit, workflow run and local Chinese OCR and speech regression results. Require SignPath to verify build origin and restrict signing to this project's `SkydiveSpeech.exe`. The product name must be `Skydive Speech for Windows`. File and product versions must match the release version. Never sign pull request builds, arbitrary uploads or third-party binaries.
3. After approval, verify the Authenticode signature, certificate identity and timestamp on the returned executable. Check the final ZIP contains only the verified executable, `QuickStart.txt` and `LICENSE`. Publish the SHA-256 of that final ZIP and its signing status on the release page.

**用户核验**　请查看对应版本的发布说明。对标明已签名的版本，解压后可在 PowerShell 中运行以下命令。应看到 `Valid`，并确认签名者与该版本的发布说明一致。SHA-256 可用于核对包的内容，不能单独证明发布者身份。

```powershell
Get-AuthenticodeSignature -LiteralPath .\SkydiveSpeech.exe |
    Select-Object Status, SignerCertificate, TimeStamperCertificate
```

## Privacy policy

Skydive Speech for Windows processes the selected Skydive overlay in memory using Windows Graphics Capture, local Chinese OCR and local speech synthesis. It does not transmit data over the network, save screenshots or reply text to disk, or send telemetry. Speech may be audible to people nearby. The build workflow uses only repository files and synthetic tests. It never receives user screen captures or replies.

Windows and Skydive operate independently under the [Microsoft Privacy Statement](https://privacy.microsoft.com/privacystatement) and [OpenAI Privacy Policy](https://openai.com/policies/privacy-policy/). See the [capture and privacy details](README.md#工作原理与隐私).

**卸载**　从托盘退出后删除解压目录即可。程序不设置开机启动，不安装证书。
