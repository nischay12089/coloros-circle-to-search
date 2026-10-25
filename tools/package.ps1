param([string]$OutputDirectory = '')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$RepoRoot = Split-Path $PSScriptRoot -Parent
if (!$OutputDirectory) { $OutputDirectory = Join-Path $RepoRoot 'dist' }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$Module = Join-Path $RepoRoot 'module'
foreach ($Required in @('bin\cts-daemon','bin\cts-launcher','bin\AndKittyInjector','lib\libcts_hook.so','module.prop','cts.rc','sepolicy.rule','service.sh','customize.sh','uninstall.sh')) {
    if (!(Test-Path -LiteralPath (Join-Path $Module $Required) -PathType Leaf)) { throw "Build first; missing $Required" }
}
New-Item -ItemType Directory $OutputDirectory -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$VersionLine = Get-Content (Join-Path $Module 'module.prop') | Where-Object { $_ -match '^version=' }
$Version = $VersionLine.Substring(8)
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid module version' }
$ZipPath = Join-Path $OutputDirectory "coloros-cts-redirect-$Version.zip"
$Stream = [IO.File]::Open($ZipPath, [IO.FileMode]::Create)
$Zip = [IO.Compression.ZipArchive]::new($Stream, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($File in Get-ChildItem -LiteralPath $Module -Recurse -File) {
        $Name = [IO.Path]::GetRelativePath($Module, $File.FullName).Replace('\','/')
        if ($Name.StartsWith('state/') -or $Name -in @('disable','remove','use-native-init')) { continue }
        $Entry = $Zip.CreateEntry($Name, [IO.Compression.CompressionLevel]::Optimal)
        $Executable = $Name.StartsWith('bin/') -or $Name.EndsWith('.sh')
        $Mode = if ($Executable) { 33261 } else { 33188 } # regular file 0755 / 0644
        $Entry.ExternalAttributes = $Mode -shl 16
        $Destination = $Entry.Open()
        try {
            if ($Name.EndsWith('.sh') -or $Name.EndsWith('.rc') -or $Name.EndsWith('.rule') -or $Name.EndsWith('.prop')) {
                $Content = [IO.File]::ReadAllText($File.FullName).Replace("`r`n","`n")
                $Bytes = [Text.UTF8Encoding]::new($false).GetBytes($Content)
                $Destination.Write($Bytes, 0, $Bytes.Length)
            } else {
                $Source = $File.OpenRead()
                try { $Source.CopyTo($Destination) } finally { $Source.Dispose() }
            }
        } finally { $Destination.Dispose() }
    }
} finally { $Zip.Dispose(); $Stream.Dispose() }
$Hash = (Get-FileHash -LiteralPath $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText($ZipPath + '.sha256', "$Hash  $([IO.Path]::GetFileName($ZipPath))`n")
Write-Host "Created $ZipPath"
Write-Host "SHA256 $Hash"
