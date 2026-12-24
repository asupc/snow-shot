[CmdletBinding()]
param(
    [string]$BuildDirectory,
    [string]$InstallDirectory,
    [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64',
    [ValidateRange(1, 256)][int]$Parallelism = 4,
    [switch]$SkipBuild,
    [ValidateSet('standalone', 'store')][string]$DistributionChannel = 'standalone',
    [switch]$StageOnly
)

$ErrorActionPreference = "Stop"
$store = $DistributionChannel -eq 'store'
if ($store -and $Architecture -ne 'x64') { throw 'The Snow Shot Store channel supports x64 only.' }
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "snow-build-environment.ps1")
$windowsTarget = Get-SnowWindowsTarget -Architecture $Architecture
if ($store -and -not $StageOnly) { throw 'Use package-snow-shot-msix.ps1 to package the Store channel.' }
$releasePreset = if ($store) { $windowsTarget.StorePreset } else { $windowsTarget.ReleasePreset }
if (-not $BuildDirectory) { $BuildDirectory = "build\$releasePreset" }
if (-not $InstallDirectory) {
    $InstallDirectory = if ($store) { "artifacts\msix\$Architecture\install" }
        elseif ($Architecture -eq 'x64') { 'artifacts\snow-shot' } else { 'artifacts\windows-arm64\snow-shot' }
}
$buildEnvironment = Set-SnowBuildEnvironment -Preset $releasePreset
$script:DumpbinPath = (Get-Command dumpbin.exe -ErrorAction Stop).Source
if (-not (Test-Path -LiteralPath $script:DumpbinPath -PathType Leaf)) {
    throw "The host PE inspection tool was not found: $script:DumpbinPath"
}
Write-Host "Visual Studio C++ tools: $env:VCToolsInstallDir"
Write-Host "MSVC toolset: $($buildEnvironment.MsvcToolset)"
Write-Host "PE dependency inspector: $script:DumpbinPath"
. (Join-Path $PSScriptRoot 'snow-shot-nsis-payload.ps1')
. (Join-Path $PSScriptRoot 'snow-shot-codec-profile.ps1')
$nativeTarget = $windowsTarget.HostArchitecture -ceq $Architecture
$nativeProbesPassed = $false

function New-SnowNativeValidation {
    param([Parameter(Mandatory)][string]$Path)
    return [ordered]@{ Platform = $windowsTarget.Platform; HostPlatform = "windows-$($windowsTarget.HostArchitecture)"
        Passed = ($nativeTarget -and $nativeProbesPassed)
        Artifacts = @([ordered]@{ Name = [IO.Path]::GetFileName($Path); Bytes = (Get-Item -LiteralPath $Path).Length
            Sha256 = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }) }
}

function Assert-SnowNativeStartup {
    param([Parameter(Mandatory)][string]$Stage, [Parameter(Mandatory)][string]$Executable,
        [Parameter(Mandatory)][string]$Version)
    if (-not $nativeTarget) { return }
    $probeDistribution = {
        param([string]$LocalAppData)
        $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $Stage "bin/$Executable.exe"))
        $start.ArgumentList.Add('--distribution-probe')
        $start.UseShellExecute = $false
        $start.CreateNoWindow = $true
        $start.RedirectStandardOutput = $true
        if ($PSBoundParameters.ContainsKey('LocalAppData')) {
            $start.Environment['LOCALAPPDATA'] = $LocalAppData
        }
        $process = [Diagnostics.Process]::new()
        $process.StartInfo = $start
        try {
            $null = $process.Start()
            $output = $process.StandardOutput.ReadToEndAsync()
            if (-not $process.WaitForExit(30000)) { $process.Kill(); throw 'Distribution probe timed out.' }
            $identity = $output.GetAwaiter().GetResult() | ConvertFrom-Json
            if ($process.ExitCode -ne 0) { throw "Distribution probe failed: $($process.ExitCode)" }
            return $identity
        } finally { $process.Dispose() }
    }
    $identity = & $probeDistribution
    if (-not $store) { return }
    if ($identity.compiledStore -ne $true -or $identity.managedByStore -ne $true -or
        $identity.channel -cne 'store') {
        throw 'The staged executable was not compiled for the Store distribution channel.'
    }
    $family = 'SnowApps.SnowShot_3pp9w6ncw7bs0'
    $localState = (Join-Path $env:LOCALAPPDATA "Packages/$family/LocalState").Replace('\', '/')
    if ($identity.packageFamily -cne $family -or
        $identity.crashCaptureDirectory.Replace('\', '/') -ine "$localState/logs/crashes" -or
        @($identity.diagnosticDirectories).Count -lt 1 -or
        $identity.diagnosticDirectories[0].Replace('\', '/') -ine "$localState/logs" -or
        @($identity.diagnosticDirectories | Where-Object {
            $_.Replace('\', '/') -notlike "*/$family/*"
        }).Count -ne 0) {
        throw 'Store diagnostics must use the stable package family rather than standalone paths.'
    }
    foreach ($unavailableRoot in @('', 'snow-shot-relative-data')) {
        $unavailable = & $probeDistribution -LocalAppData $unavailableRoot
        if ($unavailable.crashCaptureDirectory -ne '' -or
            @($unavailable.diagnosticDirectories).Count -ne 0) {
            throw 'Store diagnostics must fail closed when package-owned storage is unavailable.'
        }
    }
}

if (-not $store -and -not $StageOnly) {
    $nsisCommand = Get-Command makensis -ErrorAction SilentlyContinue
    if (-not $nsisCommand) {
        $nsisCandidates = @(
            "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
            "${env:ProgramFiles}\NSIS\makensis.exe"
        )
        $nsisPath = $nsisCandidates |
            Where-Object { Test-Path -LiteralPath $_ } |
            Select-Object -First 1
        if ($nsisPath) {
            $env:Path = "$(Split-Path -Parent $nsisPath);$env:Path"
            $nsisCommand = Get-Command makensis -ErrorAction SilentlyContinue
        }
    }
    if (-not $nsisCommand) {
        throw "NSIS compiler 'makensis' was not found. Install NSIS before packaging Snow Shot."
    }
}

function Resolve-RepoPath {
    param([Parameter(Mandatory = $true)][string]$Path)
    if ([System.IO.Path]::IsPathRooted($Path)) {
        return [System.IO.Path]::GetFullPath($Path)
    }
    return [System.IO.Path]::GetFullPath((Join-Path $repoRoot $Path))
}

function Assert-NoPeExports {
    param([Parameter(Mandatory = $true)][string]$Path)

    $headerOutput = @(& $script:DumpbinPath /nologo /headers $Path 2>&1)
    if ($LASTEXITCODE -ne 0) {
        throw "PE header inspection failed for $Path"
    }
    $exportDirectoryLines = @($headerOutput |
        Where-Object { $_ -match 'RVA \[size\] of Export Directory\s*$' })
    if ($exportDirectoryLines.Count -ne 1) {
        throw "PE header inspection found $($exportDirectoryLines.Count) export-directory entries for $Path; expected one."
    }
    if ($exportDirectoryLines[0] -notmatch '^\s+0+\s+\[\s*0+\]\s+RVA \[size\] of Export Directory\s*$') {
        throw "The application PE contains an export directory: $Path. $($exportDirectoryLines[0].Trim())"
    }

    $exportsOutput = @(& $script:DumpbinPath /nologo /exports $Path 2>&1)
    if ($LASTEXITCODE -ne 0) {
        throw "PE export inspection failed for $Path"
    }
    if ($exportsOutput -match '^\s*Section contains the following exports' -or
        $exportsOutput -match '^\s+\d+ number of (?:functions|names)\s*$') {
        throw "The application PE exports symbols even though none are allowed: $Path"
    }
}

function Assert-SnowArm64StackCookieSafety {
    param([Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$BuildDirectory,
        [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64')
    if ($Architecture -eq 'x64') { return }

    $images = @(if (Test-Path -LiteralPath $Path -PathType Container) {
        Get-ChildItem -LiteralPath $Path -Recurse -File -Filter '*.exe' -Force |
            Sort-Object FullName | Select-Object -ExpandProperty FullName
    } else { $Path })
    if ($images.Count -eq 0) {
        throw "ARM64 stack-cookie audit found no staged executables: $Path"
    }

    $cachePath = Join-Path $BuildDirectory 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cachePath -PathType Leaf)) {
        throw "ARM64 stack-cookie audit requires the configured CMake cache: $cachePath"
    }
    $pythonPaths = @(Get-Content -LiteralPath $cachePath | ForEach-Object {
        if ($_ -match '^(?:_Python3_EXECUTABLE:INTERNAL|Python3_EXECUTABLE:(?:FILEPATH|STRING))=(.+)$') {
            $Matches[1]
        }
    } | Select-Object -Unique)
    if ($pythonPaths.Count -ne 1 -or
        -not [IO.Path]::IsPathRooted($pythonPaths[0]) -or
        -not (Test-Path -LiteralPath $pythonPaths[0] -PathType Leaf)) {
        throw "ARM64 stack-cookie audit requires one available Python3 interpreter from $cachePath"
    }

    $guard = Join-Path $PSScriptRoot 'validate-arm64-stack-cookie.py'
    foreach ($image in $images) {
        & $pythonPaths[0] $guard $image
        if ($LASTEXITCODE -ne 0) {
            throw "ARM64 stack-cookie audit rejected the staged executable: $image"
        }
    }
}

function Assert-ExactStringSet {
    param(
        [Parameter(Mandatory = $true)][string]$Description,
        [AllowEmptyCollection()][string[]]$Expected = @(),
        [AllowEmptyCollection()][string[]]$Actual = @()
    )

    $expectedSet = @($Expected | Sort-Object -Unique)
    $actualSet = @($Actual | Sort-Object -Unique)
    if (($expectedSet -join "`n") -cne ($actualSet -join "`n")) {
        $expectedText = if ($expectedSet.Count -gt 0) { $expectedSet -join ", " } else { "<none>" }
        $actualText = if ($actualSet.Count -gt 0) { $actualSet -join ", " } else { "<none>" }
        throw "$Description does not match the release contract. Expected: $expectedText. Actual: $actualText."
    }
}

function Get-ValidatedStaticQtStamp {
    param(
        [Parameter(Mandatory = $true)][string]$Prefix,
        [Parameter(Mandatory = $true)][string]$ExpectedVersion,
        [Parameter(Mandatory = $true)][string]$ExpectedConfiguration,
        [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64'
    )

    $stampPath = Join-Path $Prefix "share\snow-apps\static-qt-build.json"
    if (-not (Test-Path -LiteralPath $stampPath -PathType Leaf)) {
        throw "The audited static Qt build stamp was not found: $stampPath"
    }
    try {
        $stamp = Get-Content -LiteralPath $stampPath -Raw | ConvertFrom-Json
    }
    catch {
        throw "The static Qt build stamp is invalid JSON: $stampPath. $($_.Exception.Message)"
    }

    $expectedValues = [ordered]@{
        QtVersion = $ExpectedVersion
        Configuration = $ExpectedConfiguration
        FeatureFingerprint = $script:SnowStaticQtFeatureFingerprint
    }
    foreach ($property in $expectedValues.Keys) {
        if ($stamp.PSObject.Properties.Name -notcontains $property -or
            $stamp.$property -ne $expectedValues[$property]) {
            throw "Static Qt build stamp '$property' is '$($stamp.$property)'; expected '$($expectedValues[$property])'."
        }
    }
    foreach ($property in @("SystemPng", "SystemZlib", "Timezone")) {
        if ($stamp.PSObject.Properties.Name -notcontains $property -or
            $stamp.$property -isnot [bool] -or
            $stamp.$property -ne $true) {
            throw "Static Qt build stamp '$property' must be the JSON boolean true."
        }
    }

    if (-not (Test-SnowStaticQtStamp -Stamp $stamp -Version $ExpectedVersion `
            -Configuration $ExpectedConfiguration -Architecture $Architecture)) {
        throw "The static Qt build stamp must describe the current feature policy with timezone_locale disabled."
    }
    if ($stamp.SchemaVersion -ne 5 -and $stamp.HostArchitecture -ceq $Architecture -and
        -not (Test-SnowQtHostToolHashes -Stamp $stamp -Prefix $Prefix)) {
        throw 'The installed native Qt host tools differ from their recorded hashes.'
    }
    $qtDir = Join-Path $Prefix "lib/cmake/Qt6"
    if ((Get-SnowQtKitVersion -Qt6Dir $qtDir) -cne $ExpectedVersion -or
        -not (Test-SnowQtSystemCodecKit -Qt6Dir $qtDir -Architecture $Architecture) -or
        -not (Test-SnowQtTranslationKit -Qt6Dir $qtDir) -or
        -not (Test-SnowQtArchitecture -Qt6Dir $qtDir -Architecture $Architecture -Configuration $ExpectedConfiguration)) {
        throw "The installed Qt targets do not match the audited system-codec/LTCG/timezone feature policy."
    }
    foreach ($patch in $script:SnowStaticQtSourcePatches) {
        $patchPath = Join-Path $Prefix "share\snow-apps\qt-licenses\patches\$($patch.File)"
        if (-not (Test-Path -LiteralPath $patchPath -PathType Leaf) -or
            (Get-FileHash -LiteralPath $patchPath -Algorithm SHA256).Hash.ToLowerInvariant() -cne
                $patch.SHA256) {
            throw "The installed Qt source-patch provenance is missing or altered: $patchPath"
        }
    }

    return $stamp
}

function Get-SnowShotExpectedFfmpegComponents {
    param([ValidateSet('x64', 'arm64')][string]$Architecture = 'x64')
    $expectedFfmpegComponents = [ordered]@{
        BSF = @("AAC_ADTSTOASC", "H264_MP4TOANNEXB", "HEVC_MP4TOANNEXB", "VP9_SUPERFRAME")
        DECODER = @("AAC", "APNG", "GIF", "H264", "HEVC", "PCM_F32LE", "PCM_S16LE", "PNG", "VP8", "WEBP", "WEBP_ANIM")
        ENCODER = @("AAC", "H264_MF", "H264_AMF", "H264_NVENC", "H264_QSV", "HEVC_MF", "HEVC_AMF", "HEVC_NVENC", "HEVC_QSV", "LIBWEBP_ANIM", "LIBX264", "LIBX265")
        HWACCEL = @("H264_D3D11VA", "H264_D3D11VA2", "H264_DXVA2", "HEVC_D3D11VA", "HEVC_D3D11VA2", "HEVC_DXVA2")
        PARSER = @("AAC", "AC3", "GIF", "H264", "HEVC")
        DEMUXER = @("APNG", "GIF", "MOV", "WEBP_ANIM")
        MUXER = @("APNG", "GIF", "MOV", "MP4", "WEBP")
        PROTOCOL = @("FILE")
        # Buffer sources/sinks are intrinsic libavfilter API, absent from config_components.h.
        FILTER = @("ATEMPO")
        INDEV = @()
        OUTDEV = @()
    }
    if ($Architecture -eq 'arm64') {
        $expectedFfmpegComponents.ENCODER = @($expectedFfmpegComponents.ENCODER |
            Where-Object { $_ -notin @('H264_AMF', 'H264_NVENC', 'H264_QSV', 'HEVC_AMF', 'HEVC_NVENC', 'HEVC_QSV') })
    }
    return $expectedFfmpegComponents
}

function Assert-SnowShotStaticDependencies {
    param(
        [Parameter(Mandatory = $true)][string]$InstalledRoot,
        [Parameter(Mandatory = $true)][string]$Prefix,
        [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64'
    )

    if (-not (Test-Path -LiteralPath $Prefix -PathType Container)) {
        throw "The Snow Shot static vcpkg prefix was not found: $Prefix"
    }

    $ffmpegComponentsPath = Join-Path $Prefix "share\ffmpeg\snow-shot-config-components.h"
    if (-not (Test-Path -LiteralPath $ffmpegComponentsPath -PathType Leaf)) {
        throw "The audited Snow Shot FFmpeg component header was not found: $ffmpegComponentsPath"
    }
    $componentPattern = '^#define CONFIG_(?<Name>[A-Z0-9_]+?)_(?<Kind>DEMUXER|DECODER|ENCODER|HWACCEL|PARSER|MUXER|BSF|PROTOCOL|FILTER|INDEV|OUTDEV) 1$'
    $enabledFfmpegComponents = @(Get-Content -LiteralPath $ffmpegComponentsPath | ForEach-Object {
        if ($_ -match $componentPattern) {
            [pscustomobject]@{
                Kind = $Matches.Kind
                Name = $Matches.Name
            }
        }
    })
    foreach ($entry in (Get-SnowShotExpectedFfmpegComponents -Architecture $Architecture).GetEnumerator()) {
        $actual = @($enabledFfmpegComponents |
            Where-Object { $_.Kind -ceq $entry.Key } |
            ForEach-Object { $_.Name })
        Assert-ExactStringSet -Description "Enabled FFmpeg $($entry.Key) components" `
            -Expected $entry.Value -Actual $actual
    }

    Assert-SnowShotX265Profile -Prefix $Prefix

    $libraryDirectory = Join-Path $Prefix "lib"

    $libheifConfig = Join-Path $Prefix "share\libheif\libheif-config.cmake"
    if (-not (Test-Path -LiteralPath $libheifConfig -PathType Leaf) -or
        (Get-Content -LiteralPath $libheifConfig -Raw) -notmatch
            '(?m)^find_dependency\(AOM CONFIG\)\r?$') {
        throw "The libheif target export does not declare its AOM dependency."
    }

    $libde265Artifacts = [System.Collections.Generic.List[string]]::new()
    foreach ($path in @(
        (Join-Path $Prefix "include\libde265"),
        (Join-Path $Prefix "share\libde265")
    )) {
        if (Test-Path -LiteralPath $path) {
            $libde265Artifacts.Add($path)
        }
    }
    Get-ChildItem -LiteralPath $libraryDirectory -File -Filter "*de265*" -ErrorAction SilentlyContinue |
        ForEach-Object { $libde265Artifacts.Add($_.FullName) }
    Get-ChildItem -LiteralPath (Join-Path $InstalledRoot "vcpkg\info") -File `
        -Filter "libde265_*" -ErrorAction SilentlyContinue |
        ForEach-Object { $libde265Artifacts.Add($_.FullName) }
    if ($libde265Artifacts.Count -gt 0) {
        throw "The Snow Shot static prefix contains forbidden libde265 artifacts: $($libde265Artifacts -join ', ')"
    }

    $debugDirectory = Join-Path $Prefix "debug"
    $debugDependencyArtifacts = @(if (Test-Path -LiteralPath $debugDirectory -PathType Container) {
        Get-ChildItem -LiteralPath $debugDirectory -Recurse -File
    })
    if ($debugDependencyArtifacts.Count -gt 0) {
        throw "The Release-only static prefix contains Debug artifacts: $($debugDependencyArtifacts.FullName -join ', ')"
    }

    Write-Output "Static dependency audit: $($enabledFfmpegComponents.Count) FFmpeg components checked"
}

$buildDirectory = Resolve-RepoPath $BuildDirectory
$installDirectory = Resolve-RepoPath $InstallDirectory
$artifactRoot = Resolve-RepoPath $(if ($store) { "artifacts\msix\$Architecture" }
    elseif ($Architecture -eq 'x64') { 'artifacts' } else { 'artifacts\windows-arm64' })
$artifactPrefix = $artifactRoot + [System.IO.Path]::DirectorySeparatorChar
if (-not $installDirectory.StartsWith($artifactPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "InstallDirectory must be a child of $artifactRoot"
}

$staticVcpkgInstalledRoot = $windowsTarget.InstalledRoot
$staticVcpkgPrefix = Join-Path $staticVcpkgInstalledRoot $windowsTarget.Triplet
Assert-SnowShotStaticDependencies -InstalledRoot $staticVcpkgInstalledRoot -Prefix $staticVcpkgPrefix -Architecture $Architecture
$qtPrefix = [System.IO.Path]::GetFullPath((Join-Path $buildEnvironment.Qt6Dir "..\..\.."))
$qtStamp = Get-ValidatedStaticQtStamp -Prefix $qtPrefix `
    -ExpectedVersion $script:SnowQtVersion -ExpectedConfiguration "Release" -Architecture $Architecture

$cachePath = Join-Path $buildDirectory "CMakeCache.txt"
if (-not $SkipBuild) {
    $configureArguments = @(Get-SnowConfigureArguments -Preset $releasePreset `
        -BuildDirectory $buildDirectory)
    & cmake @configureArguments
    if ($LASTEXITCODE -ne 0) {
        throw "Snow Shot release configuration failed."
    }
}
elseif (-not (Test-Path -LiteralPath $cachePath)) {
    throw "CMake cache was not found: $cachePath"
}

$requiredCacheEntries = @(
    "SNOW_APPS_BUILD_TESTS:BOOL=OFF",
    "SNOW_APPS_BUILD_BENCHMARKS:BOOL=OFF",
    "SNOW_APPS_ENABLE_RELEASE_OPTIMIZATION:BOOL=ON",
    "SNOW_APPS_ENABLE_RELEASE_SIZE_OPTIMIZATION:BOOL=ON",
    "SNOW_APPS_RELEASE_STATIC:BOOL=ON",
    "SNOW_APPS_QT_STATIC:BOOL=ON",
    "SNOW_APPS_PACKAGE_SNOW_SHOT:BOOL=$(if ($store) { 'OFF' } else { 'ON' })",
    "SNOW_APPS_BUILD_SNOW_SHOT_MINI:BOOL=$(if ($store) { 'OFF' } else { 'ON' })",
    "SNOW_SHOT_IMAGE_CODEC_BACKEND_STATIC:INTERNAL=ON",
    "QT_FEATURE_static:INTERNAL=ON",
    "QT_FEATURE_timezone:INTERNAL=ON",
    "QT_FEATURE_timezone_locale:INTERNAL=OFF"
)
$cache = Get-Content -LiteralPath $cachePath
if ($cache -notcontains "SNOW_SHOT_DISTRIBUTION_CHANNEL:STRING=$DistributionChannel" -and
    ($store -or $cache -cmatch '^SNOW_SHOT_DISTRIBUTION_CHANNEL:STRING=')) {
    throw 'The configured distribution channel differs from the packaging target.'
}
if (-not ($cache -cmatch "^SNOW_WINDOWS_ARCHITECTURE:(?:STRING|INTERNAL)=$Architecture$") -or
    -not ($cache -cmatch "^VCPKG_TARGET_TRIPLET:(?:STRING|INTERNAL)=$([regex]::Escape($windowsTarget.Triplet))$")) {
    throw 'The configured release architecture/triplet differs from the packaging target.'
}
foreach ($entry in $requiredCacheEntries) {
    if ($cache -notcontains $entry) {
        throw "Release cache is not production-safe; missing '$entry'."
    }
}

if (-not $SkipBuild) {
    [string[]]$releaseTargets = if ($store) { @('snow_shot') } else { @('snow_shot', 'snow_shot_mini') }
    & cmake --build $buildDirectory --config Release --target @releaseTargets --parallel $Parallelism
    if ($LASTEXITCODE -ne 0) {
        throw "Snow Shot release build failed."
    }
}

$thirdPartyLicenseCollector = Join-Path $PSScriptRoot "collect-third-party-licenses.ps1"
$thirdPartyLicenseDirectory = Join-Path $buildDirectory "snow_shot\third-party-licenses\third-party"
& $thirdPartyLicenseCollector `
    -Destination $thirdPartyLicenseDirectory `
    -AllowedRoot $buildDirectory `
    -VcpkgPrefix $staticVcpkgPrefix `
    -QtPrefix $qtPrefix `
    -CargoManifest (Join-Path $repoRoot "snow_rust_ffi\Cargo.toml") `
    -CargoOptions @{ (Join-Path $repoRoot "snow_rust_ffi\Cargo.toml") = @('--features', 'full') } `
    -AntDesignNotice (Join-Path $repoRoot "ant_design_qt\THIRD_PARTY_NOTICES.md") `
    -FallbackLicenseDirectory (Join-Path $repoRoot "licenses")
if ($LASTEXITCODE -ne 0) {
    throw "Snow Shot third-party license collection failed."
}

if (Test-Path -LiteralPath $installDirectory) {
    Remove-Item -LiteralPath $installDirectory -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $installDirectory | Out-Null

& cmake --install $buildDirectory --config Release --component SnowShot --prefix $installDirectory
if ($LASTEXITCODE -ne 0) {
    throw "Snow Shot install step failed."
}

$mainExecutable = Join-Path $installDirectory "bin\snow_shot.exe"
if (-not (Test-Path -LiteralPath $mainExecutable)) {
    throw "The staged application was not found: $mainExecutable"
}

$versionInfo = (Get-Item -LiteralPath $mainExecutable).VersionInfo
$expectedBinaryMetadata = @{
    CompanyName = "Snow Apps"
    FileDescription = "Snow Shot screenshot utility"
    InternalName = "snow_shot"
    LegalCopyright = "Copyright (C) 2025-2026 mg-chao"
    OriginalFilename = "snow_shot.exe"
    ProductName = "Snow Shot"
}
foreach ($property in $expectedBinaryMetadata.Keys) {
    if ($versionInfo.$property -ne $expectedBinaryMetadata[$property]) {
        throw "Snow Shot binary metadata '$property' is '$($versionInfo.$property)'; expected '$($expectedBinaryMetadata[$property])'."
    }
}

$requiredStageFiles = @(
    "bin\snow_shot.exe",
    "bin\crashpad_handler.exe",
    "share\snow-shot\licenses\LICENSES.txt"
)
$missingStageFiles = @($requiredStageFiles | Where-Object {
    -not (Test-Path -LiteralPath (Join-Path $installDirectory $_) -PathType Leaf)
})
if ($missingStageFiles.Count -gt 0) {
    throw "Release staging is missing required runtime files: $($missingStageFiles -join ', ')"
}
$licenseFiles = @(Get-ChildItem -LiteralPath (Join-Path $installDirectory 'share/snow-shot/licenses') -Recurse -File -Force)
if ($licenseFiles.Count -ne 1 -or $licenseFiles[0].Length -eq 0) {
    throw 'Windows releases must contain one nonempty consolidated LICENSES.txt.'
}

$forbiddenRuntimeFiles = @(Get-ChildItem -LiteralPath $installDirectory -Recurse -File |
    Where-Object {
        $_.Name -match '(?i)^(?:dxcompiler|dxil|msvcp\d+(?:_\d+)?|vcruntime\d+(?:_\d+)?|concrt\d+)\.dll$'
    })
if ($forbiddenRuntimeFiles.Count -gt 0) {
    throw "Static release staging contains unused bundled runtimes: $($forbiddenRuntimeFiles.FullName -join ', ')"
}

$stagedQtDlls = @(Get-ChildItem -LiteralPath $installDirectory -Recurse -File -Filter "Qt6*.dll")
if ($stagedQtDlls.Count -gt 0) {
    throw "Static Qt release staging contains Qt DLLs: $($stagedQtDlls.FullName -join ', ')"
}
$stagedQtPluginDirectory = Join-Path $installDirectory "plugins"
if (Test-Path -LiteralPath $stagedQtPluginDirectory -PathType Container) {
    throw "Static Qt release staging contains a Qt plugin directory: $stagedQtPluginDirectory"
}

$stagedExecutables = @(Get-ChildItem -LiteralPath $installDirectory -Recurse -File -Filter "*.exe")
$expectedExecutables = @("snow_shot.exe", "crashpad_handler.exe")
$unexpectedExecutables = @($stagedExecutables | Where-Object { $_.Name -notin $expectedExecutables })
if ($unexpectedExecutables.Count -gt 0) {
    throw "Release staging contains unexpected executables: $($unexpectedExecutables.FullName -join ', ')"
}

$testArtifacts = @(Get-ChildItem -LiteralPath $installDirectory -Recurse -File |
    Where-Object { $_.Name -match "(?i)(test|benchmark)" -and
        (-not $store -or $_.Extension.ToLowerInvariant() -in @('.exe', '.dll')) })
if ($testArtifacts.Count -gt 0) {
    throw "Release staging contains test or benchmark artifacts: $($testArtifacts.FullName -join ', ')"
}

$debugArtifacts = @(Get-ChildItem -LiteralPath $installDirectory -Recurse -File |
    Where-Object { $_.Extension.ToLowerInvariant() -in @(".pdb", ".ilk", ".iobj", ".ipdb") })
if ($debugArtifacts.Count -gt 0) {
    throw "Release staging contains debug artifacts: $($debugArtifacts.FullName -join ', ')"
}

$stagedBinaries = @(Get-ChildItem -LiteralPath $installDirectory -Recurse -File |
    Where-Object { $_.Extension.ToLowerInvariant() -in @(".dll", ".exe") })
$expectedBinaryPaths = @(
    "bin\snow_shot.exe",
    "bin\crashpad_handler.exe"
)
$unexpectedBinaries = @($stagedBinaries | Where-Object {
    $relativePath = [System.IO.Path]::GetRelativePath($installDirectory, $_.FullName)
    $relativePath -notin $expectedBinaryPaths
})
if ($unexpectedBinaries.Count -gt 0) {
    throw "Release staging contains unexpected binary files: $($unexpectedBinaries.FullName -join ', ')"
}
$applicationPath = Join-Path $installDirectory "bin\snow_shot.exe"
Assert-NoPeExports -Path $applicationPath
Write-Output "PE export audit: snow_shot.exe has no export directory or exported symbols"
$stagedBinDirectory = Join-Path $installDirectory "bin"
$windowsSystemDirectory = [Environment]::GetFolderPath([Environment+SpecialFolder]::System)
$debugRuntimeImports = [System.Collections.Generic.List[string]]::new()
$unresolvedImports = [System.Collections.Generic.List[string]]::new()
$unexpectedImports = [System.Collections.Generic.List[string]]::new()
$allowedSystemImports = @(
    "advapi32.dll",
    "authz.dll",
    "bcrypt.dll",
    "bcryptprimitives.dll",
    "cfgmgr32.dll",
    "combase.dll",
    "comctl32.dll",
    "comdlg32.dll",
    "crypt32.dll",
    "cryptbase.dll",
    "d2d1.dll",
    "d3d9.dll",
    "d3d11.dll",
    "d3d12.dll",
    "d3dcompiler_47.dll",
    "dbghelp.dll",
    "dnsapi.dll",
    "dwrite.dll",
    "dxcore.dll",
    "dwmapi.dll",
    "dxgi.dll",
    "gdi32.dll",
    "icu.dll",
    "imm32.dll",
    "iphlpapi.dll",
    "kernel32.dll",
    "magnification.dll",
    "mf.dll",
    "mfplat.dll",
    "mfreadwrite.dll",
    "mpr.dll",
    "mscms.dll",
    "mswsock.dll",
    "ncrypt.dll",
    "netapi32.dll",
    "netutils.dll",
    "normaliz.dll",
    "ntdll.dll",
    "ole32.dll",
    "oleacc.dll",
    "oleaut32.dll",
    "powrprof.dll",
    "propsys.dll",
    "rpcrt4.dll",
    "runtimeobject.dll",
    "sechost.dll",
    "secur32.dll",
    "setupapi.dll",
    "shell32.dll",
    "shcore.dll",
    "shlwapi.dll",
    "srvcli.dll",
    "sspicli.dll",
    "uiautomationcore.dll",
    "user32.dll",
    "userenv.dll",
    "uxtheme.dll",
    "version.dll",
    "windowscodecs.dll",
    "winhttp.dll",
    "winmm.dll",
    "ws2_32.dll",
    "wtsapi32.dll"
)
$allowedLocalImports = @{
    "snow_shot.exe" = @()
    "crashpad_handler.exe" = @()
}
foreach ($binary in $stagedBinaries) {
    Assert-SnowPeArchitecture -Path $binary.FullName -Architecture $Architecture
    $dependencyOutput = @(& $script:DumpbinPath /nologo /dependents $binary.FullName 2>&1)
    if ($LASTEXITCODE -ne 0) {
        throw "PE dependency inspection failed for $($binary.FullName)"
    }

    foreach ($line in $dependencyOutput) {
        if ($line -notmatch '^\s+([A-Za-z0-9_.-]+\.dll)\s*$') {
            continue
        }
        $dependencyName = $Matches[1]
        if ($dependencyName -match '(?i)^(?:Qt6.+d|(?:msvcp|vcruntime|concrt)\d+(?:(?:_\d+)?d(?:_.*)?|_threadsd)|ucrtbased)\.dll$') {
            $debugRuntimeImports.Add("$($binary.Name) -> $dependencyName")
        }

        if ($dependencyName -match '(?i)^(?:api|ext)-ms-') {
            continue
        }
        $binaryName = $binary.Name.ToLowerInvariant()
        $dependencyKey = $dependencyName.ToLowerInvariant()
        if ($dependencyKey -in $allowedLocalImports[$binaryName]) {
            $localDependency = Join-Path $stagedBinDirectory $dependencyName
            if (-not (Test-Path -LiteralPath $localDependency -PathType Leaf)) {
                $unresolvedImports.Add("$($binary.Name) -> $dependencyName")
            }
            continue
        }
        if ($dependencyKey -notin $allowedSystemImports) {
            $unexpectedImports.Add("$($binary.Name) -> $dependencyName")
            continue
        }
        if (-not (Test-Path -LiteralPath (Join-Path $windowsSystemDirectory $dependencyName) -PathType Leaf)) {
            $unresolvedImports.Add("$($binary.Name) -> $dependencyName")
        }
    }
}
if ($debugRuntimeImports.Count -gt 0) {
    throw "Release staging imports debug runtime libraries: $($debugRuntimeImports -join ', ')"
}
if ($unresolvedImports.Count -gt 0) {
    throw "Release staging has unresolved PE dependencies: $($unresolvedImports -join ', ')"
}
if ($unexpectedImports.Count -gt 0) {
    throw "Release staging imports non-system or disallowed libraries: $($unexpectedImports -join ', ')"
}
Write-Output "PE dependency audit: $($stagedBinaries.Count) binaries checked"
$symbolOptions = @{
    Architecture = $Architecture
}
& (Join-Path $PSScriptRoot "collect-snow-shot-symbols.ps1") -BuildDirectory $buildDirectory -InstallDirectory $installDirectory @symbolOptions

$linkMapPath = Join-Path $buildDirectory "snow_shot\Release\snow_shot.map"
if (-not (Test-Path -LiteralPath $linkMapPath -PathType Leaf)) {
    throw "The Snow Shot Release link map was not found: $linkMapPath"
}
$ffmpegRegistrationPattern =
    '^\s+[0-9A-Fa-f]+:[0-9A-Fa-f]+\s+(?<Name>ff_[A-Za-z0-9_]+_(?:bsf|decoder|encoder|hwaccel|parser|demuxer|muxer|protocol)|ff_(?:af|asrc|asink|vf|vsrc|vsink|avf|vaf)_[A-Za-z0-9_]+)\s+[0-9A-Fa-f]+\s{2,}\S'
$linkedFfmpegRegistrations = @(Select-String -LiteralPath $linkMapPath `
    -Pattern $ffmpegRegistrationPattern | ForEach-Object {
        # Filter registrations use source/sink/audio prefixes rather than a _filter suffix.
        $registration = $_.Matches[0].Groups["Name"].Value
        switch ($registration) {
            'ff_asrc_abuffer' { 'ff_abuffer_filter' }
            'ff_asink_abuffer' { 'ff_abuffersink_filter' }
            'ff_af_atempo' { 'ff_atempo_filter' }
            'ff_vsrc_buffer' { 'ff_buffer_filter' }
            'ff_vsink_buffer' { 'ff_buffersink_filter' }
            default { $registration }
        }
    })
# Native hardware encoding retains the configured parser registrations, so the
# optimized application must match the same restricted component set as FFmpeg.
$expectedFfmpegRegistrations = @(
    foreach ($entry in (Get-SnowShotExpectedFfmpegComponents -Architecture $Architecture).GetEnumerator()) {
        foreach ($name in $entry.Value) {
            "ff_$($name.ToLowerInvariant())_$($entry.Key.ToLowerInvariant())"
        }
    }
)
# FFmpeg always registers these four API endpoints, even with --disable-everything.
$expectedFfmpegRegistrations += @(
    'ff_abuffer_filter', 'ff_abuffersink_filter', 'ff_buffer_filter', 'ff_buffersink_filter')
Assert-ExactStringSet -Description "Linked FFmpeg component registrations" `
    -Expected $expectedFfmpegRegistrations -Actual $linkedFfmpegRegistrations

$forbiddenFfmpegProviderSymbols = @(
    "ff_print_debug_info2",
    "ff_mjpeg_add_icc_profile_size",
    "ff_mjpeg_encode_picture_trailer",
    "ff_mjpeg_encode_stuffing",
    "ff_speedhq_end_slice",
    "ff_speedhq_mb_y_order_to_mb",
    "ff_h261_reorder_mb_index",
    "ff_mpeg1_encode_slice_header",
    "ff_mpeg1_clean_buffers",
    "ff_h261_loop_filter",
    "ff_mpeg4_mcsel_motion"
)
$linkedForbiddenFfmpegSymbols = @($forbiddenFfmpegProviderSymbols | Where-Object {
    Select-String -LiteralPath $linkMapPath -Quiet `
        -Pattern "^\s+[0-9A-Fa-f]+:[0-9A-Fa-f]+\s+$([regex]::Escape($_))\s"
})
if ($linkedForbiddenFfmpegSymbols.Count -gt 0) {
    throw "Release link map contains disabled FFmpeg provider symbols: $($linkedForbiddenFfmpegSymbols -join ', ')"
}
Write-Output "FFmpeg link-map audit: $($linkedFfmpegRegistrations.Count) registrations and no disabled providers"

if (-not $store) {
    $cpackConfig = Join-Path $buildDirectory "CPackConfig.cmake"
    if (-not (Test-Path -LiteralPath $cpackConfig)) {
        throw "CPack configuration was not generated: $cpackConfig"
    }

    $cpackConfiguration = Get-Content -LiteralPath $cpackConfig -Raw
    $requiredCpackSettings = @{
        CPACK_CREATE_DESKTOP_LINKS = "snow_shot"
        CPACK_PACKAGE_EXECUTABLES = "snow_shot;Snow Shot"
        CPACK_PACKAGE_HOMEPAGE_URL = "https://snowshot.top"
        CPACK_PACKAGE_INSTALL_DIRECTORY = "SnowShot"
        CPACK_PACKAGE_INSTALL_REGISTRY_KEY = "SnowShot"
        CPACK_NSIS_INSTALLED_ICON_NAME = "bin\\snow_shot.exe"
    }
    foreach ($setting in $requiredCpackSettings.Keys) {
        $escapedSetting = [regex]::Escape($setting)
        $escapedValue = [regex]::Escape($requiredCpackSettings[$setting])
        $settingPresent = if ($setting -eq "CPACK_NSIS_INSTALLED_ICON_NAME") {
            $cpackConfiguration -match 'set\(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\+snow_shot\.exe"\)'
        }
        else {
            $cpackConfiguration -match "set\($escapedSetting `"$escapedValue`"\)"
        }
        if (-not $settingPresent) {
            throw "CPack configuration is missing '$setting=$($requiredCpackSettings[$setting])'."
        }
    }
    if ($cpackConfiguration -notmatch 'set\(CPACK_PACKAGE_VERSION "([^"]+)"\)') {
        throw "CPack configuration does not declare the Snow Shot package version."
    }
    $packageVersion = $Matches[1]
    $packageVersionNumeric = ($packageVersion -split "-", 2)[0]
} else {
    $packageVersion = $versionInfo.ProductVersion
    $packageVersionNumeric = $packageVersion
    if ($packageVersion -cnotmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') {
        throw 'Store packages require a stable numeric application version.'
    }
}
if ($versionInfo.FileVersion -ne "$packageVersionNumeric.0" -or
    $versionInfo.ProductVersion -ne $packageVersion) {
    throw "Snow Shot binary version '$($versionInfo.FileVersion)'/'$($versionInfo.ProductVersion)' does not match package version '$packageVersion'."
}

$platformTag = $windowsTarget.Platform

function Reset-ReleaseDirectory {
    param([Parameter(Mandatory = $true)][string]$Path)
    $fullPath = [System.IO.Path]::GetFullPath($Path)
    if (-not $fullPath.StartsWith($artifactPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to replace a release directory outside $artifactRoot`: $fullPath"
    }
    if (Test-Path -LiteralPath $fullPath) {
        Remove-Item -LiteralPath $fullPath -Recurse -Force
    }
    New-Item -ItemType Directory -Path $fullPath -Force | Out-Null
}

function New-DeterministicZip {
    param(
        [Parameter(Mandatory = $true)][string]$SourceDirectory,
        [Parameter(Mandatory = $true)][string]$Destination
    )
    Add-Type -AssemblyName System.IO.Compression
    if (Test-Path -LiteralPath $Destination) {
        Remove-Item -LiteralPath $Destination -Force
    }
    $stream = [System.IO.File]::Open($Destination, [System.IO.FileMode]::CreateNew)
    try {
        $archive = [System.IO.Compression.ZipArchive]::new(
            $stream, [System.IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            $epoch = [DateTimeOffset]::new(2000, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
            $files = @(Get-ChildItem -LiteralPath $SourceDirectory -File -Recurse | Sort-Object FullName)
            foreach ($file in $files) {
                $name = [System.IO.Path]::GetRelativePath($SourceDirectory, $file.FullName).Replace('\', '/')
                $entry = $archive.CreateEntry($name, [System.IO.Compression.CompressionLevel]::SmallestSize)
                $entry.LastWriteTime = $epoch
                $input = [System.IO.File]::OpenRead($file.FullName)
                $output = $entry.Open()
                try { $input.CopyTo($output) }
                finally { $output.Dispose(); $input.Dispose() }
            }
        }
        finally { $archive.Dispose() }
    }
    finally { $stream.Dispose() }
}

function Get-ReleaseTreeFileManifest {
    param([Parameter(Mandatory = $true)][string]$Root)

    return @(Get-ChildItem -LiteralPath $Root -Recurse -File | Sort-Object FullName | ForEach-Object {
        [pscustomobject][ordered]@{
            Path = [System.IO.Path]::GetRelativePath($Root, $_.FullName).Replace('\', '/')
            Bytes = [long]$_.Length
            Sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        }
    })
}

function Assert-ZipMatchesFileManifest {
    param(
        [Parameter(Mandatory = $true)][string]$ArchivePath,
        [Parameter(Mandatory = $true)][object[]]$FileManifest
    )

    Add-Type -AssemblyName System.IO.Compression
    $expectedFiles = @{}
    foreach ($file in $FileManifest) {
        $expectedFiles[$file.Path] = $file
    }
    $stream = [System.IO.File]::OpenRead($ArchivePath)
    try {
        $archive = [System.IO.Compression.ZipArchive]::new(
            $stream, [System.IO.Compression.ZipArchiveMode]::Read, $false)
        try {
            $entries = @($archive.Entries | Where-Object { -not $_.FullName.EndsWith('/') })
            if ($entries.Count -ne $expectedFiles.Count) {
                throw "ZIP entry count does not match the release manifest for $ArchivePath."
            }
            foreach ($entry in $entries) {
                if (-not $expectedFiles.ContainsKey($entry.FullName)) {
                    throw "ZIP contains an unexpected entry: $($entry.FullName)"
                }
                $expected = $expectedFiles[$entry.FullName]
                if ($entry.Length -ne $expected.Bytes) {
                    throw "ZIP entry size does not match the release manifest: $($entry.FullName)"
                }
                $entryStream = $entry.Open()
                try {
                    $actualHash = [System.Convert]::ToHexString(
                        [System.Security.Cryptography.SHA256]::HashData($entryStream)
                    ).ToLowerInvariant()
                }
                finally { $entryStream.Dispose() }
                if ($actualHash -cne $expected.Sha256) {
                    throw "ZIP entry hash does not match the release manifest: $($entry.FullName)"
                }
            }
        }
        finally { $archive.Dispose() }
    }
    finally { $stream.Dispose() }
}

$variantStages = [ordered]@{
    online = Join-Path $artifactRoot "snow-shot-$packageVersion-online-stage"
    offline = Join-Path $artifactRoot "snow-shot-$packageVersion-offline-stage"
    portable = Join-Path $artifactRoot "snow-shot-$packageVersion-portable-stage"
}
if ($store) { $variantStages = [ordered]@{ offline = Join-Path $artifactRoot "snow-shot-$packageVersion-store-stage" } }
foreach ($variant in $variantStages.Keys) {
    $stage = $variantStages[$variant]
    Reset-ReleaseDirectory -Path $stage
    Copy-Item -Path (Join-Path $installDirectory "*") -Destination $stage -Recurse -Force
    if ($variant -eq "portable") {
        "." | Set-Content -LiteralPath (Join-Path $stage "bin\__data_directory") `
            -Encoding ascii -NoNewline
    }
    Assert-SnowArm64StackCookieSafety -Path $stage -BuildDirectory $buildDirectory -Architecture $Architecture
    if ($store) { continue }
    $owned = @(Get-ReleaseTreeFileManifest -Root $stage | ForEach-Object {
        [ordered]@{ path = $_.Path.Replace('\', '/'); size = $_.Bytes; sha256 = $_.Sha256 }
    })
    [ordered]@{ schema = 1; platform = $platformTag; version = $packageVersion; variant = $variant; files = $owned } |
        ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $stage 'snow-shot-installation.json') -Encoding utf8NoBOM
}

if ($StageOnly) {
    $stage = $variantStages.offline
    Assert-SnowNativeStartup -Stage $stage -Executable snow_shot -Version $packageVersion
    $nativeProbesPassed = $nativeTarget
    $stageFiles = Get-ReleaseTreeFileManifest -Root $stage
    $stageAuditPath = Join-Path $buildDirectory "$DistributionChannel-stage.manifest.json"
    [ordered]@{ SchemaVersion = 1; DistributionChannel = $DistributionChannel; PackageVersion = $packageVersion;
        Architecture = $Architecture; Preset = $releasePreset; InstallFiles = $stageFiles;
        NativeValidationRequired = (-not $nativeTarget); StaticCrt = $true; StaticQt = $true;
        Qt = $qtStamp; PlatformTag = $platformTag } |
        ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $stageAuditPath -Encoding utf8NoBOM
    [pscustomobject]@{ StoreStage = $stage; AuditPath = $stageAuditPath; PackageVersion = $packageVersion;
        Architecture = $Architecture; NativeValidationRequired = (-not $nativeTarget) }
    return
}

$portableDataMarker = Join-Path $variantStages.portable "bin\__data_directory"
if (-not (Test-Path -LiteralPath $portableDataMarker -PathType Leaf) -or
    (Get-Content -LiteralPath $portableDataMarker -Raw) -cne ".") {
    throw "The portable package stage is missing its portable data-directory marker."
}

$producedPackages = @()
Assert-SnowNativeStartup -Stage $variantStages.online -Executable snow_shot -Version $packageVersion
$nativeProbesPassed = $nativeTarget
foreach ($variant in @('online', 'offline')) {
    $updateName = "snow-shot-$packageVersion-$platformTag-$variant-update"
    $updatePath = Join-Path $buildDirectory "$updateName.zip"
    New-DeterministicZip -SourceDirectory $variantStages[$variant] -Destination $updatePath
    $files = Get-ReleaseTreeFileManifest -Root $variantStages[$variant]
    Assert-ZipMatchesFileManifest -ArchivePath $updatePath -FileManifest $files
    $hash = (Get-FileHash -LiteralPath $updatePath -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $updateName.zip" | Set-Content -LiteralPath "$updatePath.sha256" -Encoding ascii
    [ordered]@{ SchemaVersion = 3; PackageVersion = $packageVersion; Variant = $variant;
        Architecture = $Architecture; Platform = $platformTag; Preset = $releasePreset;
        NativeValidationRequired = (-not $nativeTarget); NativeValidation = (New-SnowNativeValidation $updatePath);
        InstallFiles = $files; Archive = [ordered]@{ Path = "$updateName.zip";
            Bytes = (Get-Item -LiteralPath $updatePath).Length; Sha256 = $hash } } |
        ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $buildDirectory "$updateName.manifest.json") -Encoding utf8NoBOM
}
# NSIS still uses MAX_PATH for payload input, including long third-party license names.
$nsisWorkDirectory = Join-Path $repoRoot "build\nsis-$Architecture"
New-Item -ItemType Directory -Path $nsisWorkDirectory -Force | Out-Null
foreach ($variant in @("online", "offline")) {
    $packageBaseName = "snow-shot-$packageVersion-$platformTag-$variant"
    $variantConfig = Join-Path $buildDirectory "CPackConfig-$variant.cmake"
    $baseConfigPath = $cpackConfig.Replace('\', '/')
    $stagePath = $variantStages[$variant].Replace('\', '/')
    $packageDirectory = $nsisWorkDirectory.Replace('\', '/')
    $nsisPayload = New-SnowShotNsisPayload -BuildDirectory $buildDirectory `
        -Stage $variantStages[$variant] -Archive (Join-Path $nsisWorkDirectory "$packageBaseName.7z") `
        -Architecture $Architecture
    @"
include("$baseConfigPath")
set(CPACK_INSTALL_CMAKE_PROJECTS "")
set(CPACK_INSTALLED_DIRECTORIES "$stagePath;/")
set(CPACK_PACKAGE_DIRECTORY "$packageDirectory")
set(CPACK_PACKAGE_FILE_NAME "$packageBaseName")
string(REPLACE "snow-shot-$packageVersion-$platformTag.exe" "$packageBaseName.exe" CPACK_NSIS_DEFINES "`${CPACK_NSIS_DEFINES}")
"@ | Set-Content -LiteralPath $variantConfig -Encoding utf8
    Add-Content -LiteralPath $variantConfig -Value $nsisPayload.CPackDefinitions -Encoding utf8
    $packagePath = Join-Path $buildDirectory "$packageBaseName.exe"
    if (Test-Path -LiteralPath $packagePath) { Remove-Item -LiteralPath $packagePath -Force }
    if (Test-Path -LiteralPath "$packagePath.sha256") { Remove-Item -LiteralPath "$packagePath.sha256" -Force }
    Push-Location $buildDirectory
    try { & cpack --config $variantConfig -G NSIS -C Release }
    finally { Pop-Location }
    if ($LASTEXITCODE -eq 0) {
        foreach ($suffix in @(".exe", ".exe.sha256")) {
            Move-Item -LiteralPath (Join-Path $nsisWorkDirectory "$packageBaseName$suffix") `
                -Destination (Join-Path $buildDirectory "$packageBaseName$suffix") -Force
        }
    }
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $packagePath -PathType Leaf)) {
        throw "NSIS $variant packaging failed."
    }
    $installerVersionInfo = (Get-Item -LiteralPath $packagePath).VersionInfo
    $expectedInstallerMetadata = @{
        CompanyName = "Snow Apps"
        FileDescription = "Snow Shot installer"
        FileVersion = "$packageVersionNumeric.0"
        InternalName = "snow-shot-installer"
        LegalCopyright = "Copyright (C) 2025-2026 mg-chao"
        OriginalFilename = "$packageBaseName.exe"
        ProductName = "Snow Shot"
        ProductVersion = $packageVersion
    }
    foreach ($property in $expectedInstallerMetadata.Keys) {
        if ($installerVersionInfo.$property -ne $expectedInstallerMetadata[$property]) {
            throw "Snow Shot $variant installer metadata '$property' is '$($installerVersionInfo.$property)'; expected '$($expectedInstallerMetadata[$property])'."
        }
    }
    $checksumPath = "$packagePath.sha256"
    $installerHash = (Get-FileHash -LiteralPath $packagePath -Algorithm SHA256).Hash.ToLowerInvariant()
    if (-not (Test-Path -LiteralPath $checksumPath -PathType Leaf) -or
        (Get-Content -LiteralPath $checksumPath -Raw) -notmatch [regex]::Escape($installerHash)) {
        throw "The generated installer checksum does not match $packageBaseName.exe."
    }
    $stageFileManifest = Get-ReleaseTreeFileManifest -Root $variantStages[$variant]
    $manifestPath = Join-Path $buildDirectory "$packageBaseName.manifest.json"
    [ordered]@{
        SchemaVersion = 2
        PackageVersion = $packageVersion
        Variant = $variant
        Preset = $releasePreset
        Architecture = $Architecture
        Platform = $platformTag
        NativeValidationRequired = (-not $nativeTarget)
        NativeValidation = (New-SnowNativeValidation $packagePath)
        StaticCrt = $true
        StaticQt = $true
        StaticImageCodecBackend = $true
        Qt = $qtStamp
        InstallTreeBytes = [long](($stageFileManifest | Measure-Object -Property Bytes -Sum).Sum)
        InstallFiles = $stageFileManifest
        InstallerPayload = $nsisPayload.Report
        Installer = [ordered]@{
            Path = (Split-Path -Leaf $packagePath)
            Bytes = (Get-Item -LiteralPath $packagePath).Length
            Sha256 = $installerHash
        }
    } | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $manifestPath -Encoding utf8
    $producedPackages += $packagePath
    Write-Output "Snow Shot $variant installer: $packagePath"
    Write-Output "Snow Shot $variant installer checksum: $checksumPath"
    Write-Output "Snow Shot $variant release manifest: $manifestPath"
}

$portableBaseName = "snow-shot-$packageVersion-$platformTag-portable"
$portableArchivePath = Join-Path $buildDirectory "$portableBaseName.zip"
New-DeterministicZip -SourceDirectory $variantStages.portable -Destination $portableArchivePath
$portableArchiveHash =
    (Get-FileHash -LiteralPath $portableArchivePath -Algorithm SHA256).Hash.ToLowerInvariant()
$portableChecksumPath = "$portableArchivePath.sha256"
"$portableArchiveHash  $portableBaseName.zip" |
    Set-Content -LiteralPath $portableChecksumPath -Encoding ascii
$portableStageFileManifest = Get-ReleaseTreeFileManifest -Root $variantStages.portable
Assert-ZipMatchesFileManifest -ArchivePath $portableArchivePath `
    -FileManifest $portableStageFileManifest
$portableManifestPath = Join-Path $buildDirectory "$portableBaseName.manifest.json"
[ordered]@{
    SchemaVersion = 2
    PackageVersion = $packageVersion
    Variant = "portable"
    Preset = $releasePreset
    Architecture = $Architecture
    Platform = $platformTag
    NativeValidationRequired = (-not $nativeTarget)
    NativeValidation = (New-SnowNativeValidation $portableArchivePath)
    StaticCrt = $true
    StaticQt = $true
    StaticImageCodecBackend = $true
    Qt = $qtStamp
    InstallTreeBytes = [long](($portableStageFileManifest | Measure-Object -Property Bytes -Sum).Sum)
    InstallFiles = $portableStageFileManifest
    Archive = [ordered]@{
        Path = (Split-Path -Leaf $portableArchivePath)
        Bytes = (Get-Item -LiteralPath $portableArchivePath).Length
        Sha256 = $portableArchiveHash
    }
} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $portableManifestPath -Encoding utf8
$producedPackages += $portableArchivePath
Write-Output "Snow Shot portable archive: $portableArchivePath"
Write-Output "Snow Shot portable archive checksum: $portableChecksumPath"
Write-Output "Snow Shot portable release manifest: $portableManifestPath"
Write-Output "Snow Shot audited install tree: $installDirectory"

. (Join-Path $PSScriptRoot "package-snow-shot-mini.ps1")

# Store staging returns above; it must never invoke this release step recursively.
if (-not $store -and -not $StageOnly -and $Architecture -eq 'x64') {
    if ($packageVersion -ceq $packageVersionNumeric) {
        & (Join-Path $PSScriptRoot 'package-snow-shot-msix.ps1') -Architecture x64 `
            -OutputDirectory (Join-Path $repoRoot "artifacts/msix/$packageVersion") `
            -ExpectedVersion $packageVersion `
            -Parallelism $Parallelism -SkipBuild:$SkipBuild
    } else {
        Write-Output 'Skipping MSIX generation: the Store channel requires a stable numeric version.'
    }
}
