# Run from the repository root after build.cmd all package.
$ErrorActionPreference = 'Stop'
$exe = Get-Item -LiteralPath 'out/SkydiveSpeech.exe'
$info = $exe.VersionInfo
$version = $info.ProductVersion
if ($info.ProductName -cne 'Skydive Speech for Windows' -or
    $info.OriginalFilename -cne $exe.Name -or $version -cnotmatch '^[0-9]+\.[0-9]+\.[0-9]+$' -or
    $info.FileVersion -cne $version) {
    throw 'Incorrect executable metadata'
}
if ($env:GITHUB_REF -like 'refs/tags/*' -and $env:GITHUB_REF -cne "refs/tags/v$version") {
    throw "Release tag does not match version $version"
}

$path = "out/SkydiveSpeechWindows-v$version-win-x64.zip"
$expected = @($exe, (Get-Item -LiteralPath 'QuickStart.txt'), (Get-Item -LiteralPath 'LICENSE'))
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $path).Path)
try {
    if ($archive.Entries.Count -ne $expected.Count) { throw 'Unexpected ZIP entry count' }
    foreach ($file in $expected) {
        $entry = $archive.GetEntry($file.Name)
        if (!$entry -or $entry.Length -ne $file.Length) { throw "Missing or invalid $($file.Name)" }
        $stream = $entry.Open()
        try { $hash = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
        finally { $stream.Dispose() }
        if ($hash -ne (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash) {
            throw "Wrong contents for $($file.Name)"
        }
    }
} finally { $archive.Dispose() }

$sha = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
Write-Output "$path SHA-256 $sha"
if ($env:GITHUB_OUTPUT) { Add-Content -LiteralPath $env:GITHUB_OUTPUT -Value "package=$path" }
if ($env:GITHUB_STEP_SUMMARY) {
    Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Value "Unsigned Windows x64 build v$version. SHA-256 **$sha**"
}
