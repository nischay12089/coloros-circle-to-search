param(
    [string]$SdkRoot = $env:ANDROID_HOME,
    [string]$JdkRoot = $env:JAVA_HOME,
    [string]$Cmake = 'cmake',
    [string]$Ninja = 'ninja',
    [string]$BuildRoot = '',
    [string]$LsplantRoot = '',
    [string]$InjectorRoot = '',
    [string]$DobbyAar = '',
    [int]$Jobs = 8
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$RepoRoot = Split-Path $PSScriptRoot -Parent
$Manifest = Get-Content (Join-Path $RepoRoot 'dependencies.json') -Raw | ConvertFrom-Json
if (!$BuildRoot) { $BuildRoot = Join-Path $RepoRoot 'work' }
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
if (!$SdkRoot) { $SdkRoot = Join-Path $env:LOCALAPPDATA 'Android\Sdk' }
if (!$JdkRoot) { $JdkRoot = 'C:\Program Files\Android\Android Studio\jbr' }
$NdkRoot = Join-Path $SdkRoot ('ndk\' + $Manifest.ndk)
$Javac = Join-Path $JdkRoot 'bin\javac.exe'
$D8 = Join-Path $SdkRoot 'build-tools\36.1.0\d8.bat'
foreach ($Required in @($Javac, $D8, (Join-Path $NdkRoot 'build\cmake\android.toolchain.cmake'))) {
    if (!(Test-Path -LiteralPath $Required -PathType Leaf)) { throw "Missing tool: $Required" }
}
$Cmake = (Get-Command $Cmake -ErrorAction Stop).Source
$Ninja = (Get-Command $Ninja -ErrorAction Stop).Source
function Run([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed with exit code $LASTEXITCODE" }
}
function SourceCheckout([string]$Name, [string]$Override) {
    $Pin = $Manifest.dependencies | Where-Object name -EQ $Name
    $Destination = if ($Override) { [IO.Path]::GetFullPath($Override) } else { Join-Path $BuildRoot "deps\$Name" }
    if (!(Test-Path -LiteralPath $Destination)) {
        Run 'git' @('clone', '--no-checkout', '--filter=blob:none', $Pin.url, $Destination)
        Run 'git' @('-C', $Destination, 'checkout', '--detach', $Pin.commit)
    }
    $Head = (& git -C $Destination rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or $Head -ne $Pin.commit) { throw "$Name checkout must be at $($Pin.commit); refusing to change an existing checkout" }
    foreach ($Submodule in $Pin.submodules) {
        Run 'git' @('-C', $Destination, 'submodule', 'update', '--init', '--recursive', '--depth', '1', '--', $Submodule)
    }
    return $Destination
}
New-Item -ItemType Directory -Path $BuildRoot -Force | Out-Null
# Keep native output out of SourceCheckout's returned value.
$LsplantPin = $Manifest.dependencies | Where-Object name -EQ 'LSPlant'
$InjectorPin = $Manifest.dependencies | Where-Object name -EQ 'AndKittyInjector'
if (!$LsplantRoot) { $LsplantRoot = Join-Path $BuildRoot 'deps\LSPlant' }
if (!$InjectorRoot) { $InjectorRoot = Join-Path $BuildRoot 'deps\AndKittyInjector' }
SourceCheckout 'LSPlant' $LsplantRoot | Out-Host
SourceCheckout 'AndKittyInjector' $InjectorRoot | Out-Host
$LsplantRoot = [IO.Path]::GetFullPath($LsplantRoot)
$InjectorRoot = [IO.Path]::GetFullPath($InjectorRoot)
$DobbyPin = $Manifest.dependencies | Where-Object name -EQ 'Dobby'
if (!$DobbyAar) { $DobbyAar = Join-Path $BuildRoot 'deps\dobby-1.2.aar' }
if (!(Test-Path -LiteralPath $DobbyAar)) {
    New-Item -ItemType Directory (Split-Path $DobbyAar -Parent) -Force | Out-Null
    Invoke-WebRequest -UseBasicParsing $DobbyPin.url -OutFile $DobbyAar
}
if ((Get-FileHash -LiteralPath $DobbyAar -Algorithm SHA256).Hash.ToLowerInvariant() -ne $DobbyPin.sha256) {
    throw 'Dobby AAR checksum mismatch'
}
$DobbyExtract = Join-Path $BuildRoot 'dobby-prefab'
New-Item -ItemType Directory $DobbyExtract -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$Archive = [IO.Compression.ZipFile]::OpenRead([IO.Path]::GetFullPath($DobbyAar))
try {
    foreach ($Entry in $Archive.Entries) {
        if (!$Entry.FullName.StartsWith('prefab/') -or $Entry.FullName.EndsWith('/')) { continue }
        $Destination = [IO.Path]::GetFullPath((Join-Path $DobbyExtract $Entry.FullName))
        if (!$Destination.StartsWith($DobbyExtract + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe archive path' }
        New-Item -ItemType Directory (Split-Path $Destination -Parent) -Force | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($Entry, $Destination, $true)
    }
} finally { $Archive.Dispose() }
$Classes = Join-Path $BuildRoot 'callback-classes'
$Dex = Join-Path $BuildRoot 'callback-dex'
$Generated = Join-Path $BuildRoot 'generated'
New-Item -ItemType Directory $Classes, $Dex, $Generated -Force | Out-Null
Run $Javac @('--release', '8', '-d', $Classes, (Join-Path $RepoRoot 'bridge\dev\cts\NativeCallback.java'))
Run $D8 @('--min-api', '29', '--output', $Dex, (Join-Path $Classes 'dev\cts\NativeCallback.class'))
$Bytes = [IO.File]::ReadAllBytes((Join-Path $Dex 'classes.dex'))
$Header = "#pragma once`n#include <cstddef>`ninline const unsigned char callback_dex[] = {" + ($Bytes -join ',') + "};`ninline constexpr std::size_t callback_dex_size = sizeof(callback_dex);`n"
[IO.File]::WriteAllText((Join-Path $Generated 'callback_dex.hpp'), $Header)
$NativeBuild = Join-Path $BuildRoot 'native'
$InjectorBuild = Join-Path $BuildRoot 'injector'
$Common = @('-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$($Ninja.Replace('\','/'))", "-DCMAKE_TOOLCHAIN_FILE=$($NdkRoot.Replace('\','/'))/build/cmake/android.toolchain.cmake", '-DANDROID_ABI=arm64-v8a', '-DANDROID_PLATFORM=android-29', '-DANDROID_STL=c++_static', '-DCMAKE_BUILD_TYPE=Release')
Run $Cmake (@('-S', $RepoRoot, '-B', $NativeBuild) + $Common + @("-DLSPLANT_SOURCE_DIR=$($LsplantRoot.Replace('\','/'))", "-DDOBBY_PREFAB_DIR=$($DobbyExtract.Replace('\','/'))/prefab/modules/dobby", "-DCALLBACK_INCLUDE_DIR=$($Generated.Replace('\','/'))"))
Run $Cmake @('--build', $NativeBuild, '--target', 'cts_hook', 'cts-daemon', 'cts-rom-daemon', 'cts-launcher', 'cts-binder-probe', '--parallel', "$Jobs")
Run $Cmake (@('-S', $InjectorRoot, '-B', $InjectorBuild) + $Common)
Run $Cmake @('--build', $InjectorBuild, '--target', 'AndKittyInjector', '--parallel', "$Jobs")
$Module = Join-Path $RepoRoot 'module'
New-Item -ItemType Directory (Join-Path $Module 'bin'), (Join-Path $Module 'lib'), (Join-Path $Module 'licenses') -Force | Out-Null
Copy-Item (Join-Path $NativeBuild 'cts-daemon'), (Join-Path $NativeBuild 'cts-launcher') (Join-Path $Module 'bin') -Force
Copy-Item (Join-Path $InjectorBuild 'AndKittyInjector\AndKittyInjector') (Join-Path $Module 'bin\AndKittyInjector') -Force
Copy-Item (Join-Path $NativeBuild 'libcts_hook.so') (Join-Path $Module 'lib\libcts_hook.so') -Force
$Strip = Join-Path $NdkRoot 'toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-strip.exe'
foreach ($Binary in @(Get-ChildItem (Join-Path $Module 'bin'), (Join-Path $Module 'lib') -File)) {
    Run $Strip @('--strip-unneeded', $Binary.FullName)
}
Copy-Item (Join-Path $RepoRoot 'third_party\licenses\*') (Join-Path $Module 'licenses') -Force
Copy-Item (Join-Path $RepoRoot 'THIRD_PARTY_NOTICES.md') (Join-Path $Module 'licenses\THIRD_PARTY_NOTICES.md') -Force
$RomSystem = Join-Path $RepoRoot 'rom\system'
New-Item -ItemType Directory (Join-Path $RomSystem 'bin'), (Join-Path $RomSystem 'lib64'), (Join-Path $RomSystem 'etc\cts_redirect\licenses') -Force | Out-Null
Copy-Item (Join-Path $NativeBuild 'cts-rom-daemon') (Join-Path $RomSystem 'bin\cts-daemon') -Force
Copy-Item (Join-Path $Module 'bin\AndKittyInjector') (Join-Path $RomSystem 'bin\cts-injector') -Force
Copy-Item (Join-Path $Module 'lib\libcts_hook.so') (Join-Path $RomSystem 'lib64\libcts_hook.so') -Force
Run $Strip @('--strip-unneeded', (Join-Path $RomSystem 'bin\cts-daemon'))
Copy-Item (Join-Path $RepoRoot 'third_party\licenses\*') (Join-Path $RomSystem 'etc\cts_redirect\licenses') -Force
Copy-Item (Join-Path $RepoRoot 'THIRD_PARTY_NOTICES.md') (Join-Path $RomSystem 'etc\cts_redirect\licenses\THIRD_PARTY_NOTICES.md') -Force
Write-Host "Built and staged module at $Module. Nothing was installed on a device."
Write-Host "Standalone ROM structure staged at $RomSystem. Apply rom/tools/patch_policy.py before repacking."
