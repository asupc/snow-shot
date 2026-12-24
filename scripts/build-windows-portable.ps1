[CmdletBinding()]
param(
    [ValidateSet(
        "snow-shot-msvc-release",
        "snow-shot-msvc-fast",
        "snow-shot-msvc-arm64-release",
        "snow-shot-msvc-arm64-fast"
    )]
    [string]$Preset = "snow-shot-msvc-release",
    [string]$OutputDirectory = "",
    [switch]$Clean,
    [switch]$Reconfigure,
    [switch]$SkipBuild,
    [switch]$NoZip
)

if ($PSVersionTable.PSVersion -lt [version]"7.2") {
    $pwsh = Get-Command pwsh.exe -ErrorAction SilentlyContinue
    if (-not $pwsh) {
        throw "PowerShell 7.2 or newer is required. Install PowerShell 7 and rerun this script."
    }
    $forwardedArguments = @()
    foreach ($parameter in $PSBoundParameters.GetEnumerator()) {
        if ($parameter.Value -is [switch]) {
            if ($parameter.Value.IsPresent) { $forwardedArguments += "-$($parameter.Key)" }
        }
        else {
            $forwardedArguments += "-$($parameter.Key)"
            $forwardedArguments += [string]$parameter.Value
        }
    }
    & $pwsh.Source -NoProfile -File $PSCommandPath @forwardedArguments
    exit $LASTEXITCODE
}

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "snow-build-environment.ps1")
$windowsTarget = Get-SnowWindowsTarget -Preset $Preset

try {
    $buildEnvironment = Set-SnowBuildEnvironment -Preset $Preset
}
catch {
    $kitDirectory = if ($windowsTarget.Architecture -eq "arm64") {
        "msvc2026_arm64-static-system-codecs"
    }
    else {
        "msvc2026_64-static-system-codecs"
    }
    Write-Host ""
    Write-Host "Static Qt $script:SnowQtVersion for preset $Preset is not available."
    Write-Host "Build the static Qt kit once, then rerun this script:"
    if ($windowsTarget.Architecture -eq "arm64") {
        Write-Host "  scripts\build-static-qt.ps1 -Architecture arm64 ``"
        Write-Host "    -HostQtPrefix .tools\qt\$($script:SnowQtVersion)\msvc2026_64-static-system-codecs ``"
        Write-Host "    -InstallPrefix .tools\qt\$($script:SnowQtVersion)\$kitDirectory"
    }
    else {
        Write-Host "  scripts\build-static-qt.ps1 -InstallPrefix .tools\qt\$($script:SnowQtVersion)\$kitDirectory"
    }
    throw
}

$buildDirectory = Join-Path $repoRoot "build\$Preset"
$configuration = $windowsTarget.Configuration
$builtExecutable = Join-Path $buildDirectory "snow_shot\$configuration\snow_shot.exe"

if (-not $SkipBuild) {
    Write-Host "Building Snow Shot portable ($Preset)..."
    & (Join-Path $PSScriptRoot "build.ps1") -Preset $Preset -Target "snow_shot" `
        -Clean:$Clean -Reconfigure:$Reconfigure
    if ($LASTEXITCODE -ne 0) {
        throw "Snow Shot build failed."
    }
}
if (-not (Test-Path -LiteralPath $builtExecutable -PathType Leaf)) {
    throw "Snow Shot executable was not found: $builtExecutable"
}

$packageVersion = (Get-Item -LiteralPath $builtExecutable).VersionInfo.ProductVersion
if ([string]::IsNullOrWhiteSpace($packageVersion)) {
    throw "Unable to read the Snow Shot version from $builtExecutable"
}

# Collect the third-party license inventory required by cmake --install.
$thirdPartyLicenseDirectory = Join-Path $buildDirectory "snow_shot\third-party-licenses\third-party"
$vcpkgPrefix = Join-Path $windowsTarget.InstalledRoot $windowsTarget.Triplet
$qtPrefix = [System.IO.Path]::GetFullPath((Join-Path $buildEnvironment.Qt6Dir "..\..\.."))
$rustFfiCargoManifest = Join-Path $repoRoot "snow_rust_ffi\Cargo.toml"
$licenseManifests = @($rustFfiCargoManifest)
& (Join-Path $PSScriptRoot "collect-third-party-licenses.ps1") `
    -Destination $thirdPartyLicenseDirectory `
    -AllowedRoot $buildDirectory `
    -VcpkgPrefix $vcpkgPrefix `
    -QtPrefix $qtPrefix `
    -CargoManifest $licenseManifests `
    -CargoOptions @{
        $rustFfiCargoManifest = @("--features", "full")
    } `
    -AntDesignNotice (Join-Path $repoRoot "ant_design_qt\THIRD_PARTY_NOTICES.md") `
    -FallbackLicenseDirectory (Join-Path $repoRoot "licenses")
if ($LASTEXITCODE -ne 0) {
    throw "Snow Shot third-party license collection failed."
}

$stageName = "snow-shot-$packageVersion-$($windowsTarget.Platform)-portable"
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $stageDirectory = Join-Path $repoRoot "artifacts\portable\$stageName"
}
elseif ([System.IO.Path]::IsPathRooted($OutputDirectory)) {
    $stageDirectory = [System.IO.Path]::GetFullPath($OutputDirectory)
}
else {
    $stageDirectory = [System.IO.Path]::GetFullPath((Join-Path $repoRoot $OutputDirectory))
}
if ($stageDirectory -eq $repoRoot -or
    $stageDirectory -eq [System.IO.Path]::GetPathRoot($stageDirectory).TrimEnd("\")) {
    throw "Refusing to replace the portable output directory: $stageDirectory"
}
if (Test-Path -LiteralPath $stageDirectory) {
    Remove-Item -LiteralPath $stageDirectory -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stageDirectory | Out-Null

Write-Host "Staging portable files into $stageDirectory..."
& cmake --install $buildDirectory --config $configuration --component SnowShot --prefix $stageDirectory
if ($LASTEXITCODE -ne 0) {
    throw "Snow Shot install step failed."
}

# Marker read by ApplicationStorage: portable data lives alongside snow_shot.exe.
Set-Content -LiteralPath (Join-Path $stageDirectory "bin\__data_directory") `
    -Value "." -Encoding ascii -NoNewline

$portableExecutable = Join-Path $stageDirectory "bin\snow_shot.exe"
if (-not (Test-Path -LiteralPath $portableExecutable -PathType Leaf)) {
    throw "The portable executable was not staged: $portableExecutable"
}

Write-Host "Snow Shot portable directory: $stageDirectory"
Write-Host "Snow Shot portable executable: $portableExecutable"
if (-not $NoZip) {
    $zipPath = Join-Path (Split-Path -Parent $stageDirectory) "$stageName.zip"
    if (Test-Path -LiteralPath $zipPath) {
        Remove-Item -LiteralPath $zipPath -Force
    }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::CreateFromDirectory(
        $stageDirectory, $zipPath, [System.IO.Compression.CompressionLevel]::Optimal, $false)
    $zipHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host "Snow Shot portable archive: $zipPath"
    Write-Host "Snow Shot portable archive SHA256: $zipHash"
}

# 部署到本地安装目录：只更新程序与资源，配置与运行数据保留在目标目录中。
$installDirectory = "D:\apps\snow-shot"
$portableBinDirectory = Join-Path $stageDirectory "bin"
$preservedNames = @("config.json", "__data_directory", "logs", "pinned_windows_v2")

Write-Host "Deploying Snow Shot portable files into $installDirectory..."
if (-not (Test-Path -LiteralPath $installDirectory -PathType Container)) {
    New-Item -ItemType Directory -Force -Path $installDirectory | Out-Null
}

# 结束安装目录下正在运行的进程（含 crashpad_handler），避免占用 exe/dll 导致覆盖失败。
$installRoot = [System.IO.Path]::GetFullPath($installDirectory).TrimEnd('\') + '\'
for ($attempt = 0; $attempt -lt 5; $attempt++) {
    $running = @(Get-Process -ErrorAction SilentlyContinue | Where-Object {
        try {
            $_.Path -and ([System.IO.Path]::GetFullPath($_.Path).StartsWith(
                $installRoot, [System.StringComparison]::OrdinalIgnoreCase))
        }
        catch {
            $false
        }
    })
    if ($running.Count -eq 0) {
        break
    }
    # 先结束主程序，避免其退出过程中重新拉起或持有 handler 句柄。
    $ordered = @($running | Sort-Object { $_.ProcessName -ne 'snow_shot' })
    Write-Host "Stopping running processes from ${installDirectory}: $($ordered.Id -join ', ')"
    foreach ($process in $ordered) {
        Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
    }
    foreach ($process in $ordered) {
        Wait-Process -Id $process.Id -Timeout 10 -ErrorAction SilentlyContinue
    }
}

foreach ($item in Get-ChildItem -LiteralPath $portableBinDirectory -Force) {
    if ($preservedNames -contains $item.Name) {
        Write-Host "  Skipped $($item.Name) (configuration or runtime data)."
        continue
    }
    $destination = Join-Path $installDirectory $item.Name
    try {
        if (Test-Path -LiteralPath $destination) {
            Remove-Item -LiteralPath $destination -Recurse -Force
        }
        Copy-Item -LiteralPath $item.FullName -Destination $destination -Recurse -Force
        Remove-Item -LiteralPath $item.FullName -Recurse -Force
    }
    catch {
        throw "Failed to deploy $($item.Name) into ${installDirectory}: $($_.Exception.Message)"
    }
    Write-Host "  Deployed $($item.Name)."
}
Write-Host "Snow Shot deployed to: $installDirectory"
$installedExecutable = Join-Path $installDirectory "snow_shot.exe"
Write-Host "Starting Snow Shot: $installedExecutable"
Start-Process -FilePath $installedExecutable -WorkingDirectory $installDirectory
