param([string]$OutputDirectory = '')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$RepoRoot = Split-Path $PSScriptRoot -Parent
$RomRoot = Join-Path $RepoRoot 'rom'
if (!$OutputDirectory) { $OutputDirectory = Join-Path $RepoRoot 'dist' }
foreach ($Required in @('system\bin\cts-daemon','system\bin\cts-injector','system\lib64\libcts_hook.so','system\etc\init\cts_redirect.rc','system\etc\selinux\cts_redirect.cil','tools\patch_policy.py','README.md')) {
    if (!(Test-Path -LiteralPath (Join-Path $RomRoot $Required) -PathType Leaf)) { throw "Missing ROM file $Required; run build.ps1 first" }
}
$VersionLine = Get-Content (Join-Path $RepoRoot 'module\module.prop') | Where-Object { $_ -match '^version=' }
$Version = $VersionLine.Substring(8)
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid version' }
New-Item -ItemType Directory $OutputDirectory -Force | Out-Null
$ZipPath = Join-Path ([IO.Path]::GetFullPath($OutputDirectory)) "coloros-cts-system-$Version.zip"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$Stream = [IO.File]::Open($ZipPath, [IO.FileMode]::Create)
$Zip = [IO.Compression.ZipArchive]::new($Stream, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($File in Get-ChildItem -LiteralPath $RomRoot -Recurse -File) {
        $Name = [IO.Path]::GetRelativePath($RomRoot, $File.FullName).Replace('\','/')
        if ($Name.Contains('__pycache__/') -or $Name.EndsWith('.pyc')) { continue }
        $Entry = $Zip.CreateEntry($Name, [IO.Compression.CompressionLevel]::Optimal)
        $Executable = $Name.StartsWith('system/bin/') -or $Name.EndsWith('.py')
        $Entry.ExternalAttributes = $(if ($Executable) { 33261 } else { 33188 }) -shl 16
        $Destination = $Entry.Open()
        $Source = $File.OpenRead()
        try { $Source.CopyTo($Destination) } finally { $Source.Dispose(); $Destination.Dispose() }
    }
} finally { $Zip.Dispose(); $Stream.Dispose() }
$Hash = (Get-FileHash -LiteralPath $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText($ZipPath + '.sha256', "$Hash  $([IO.Path]::GetFileName($ZipPath))`n")
Write-Host "Created standalone ROM overlay $ZipPath"
Write-Host "Not a flashable module or image. Run its policy patcher and apply image metadata before repacking."
