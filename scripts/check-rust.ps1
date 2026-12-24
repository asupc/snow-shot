[CmdletBinding()]
param(
    [switch]$Fix,
    [string[]]$Workspace = @(),
    [string[]]$Package = @()
)

$ErrorActionPreference = "Stop"
$workspaceRoot = Split-Path -Parent $PSScriptRoot

# cargo check/clippy execute the ffmpeg-sys-next build script, which locates
# FFmpeg through FFMPEG_DIR, vcpkg, or pkg-config. The CMake build always sets
# FFMPEG_DIR explicitly; when linting standalone, fall back to the
# repository-managed vcpkg installation so the documented command works without
# a configured build tree.
if ([string]::IsNullOrWhiteSpace($env:FFMPEG_DIR)) {
    $ffmpegCandidates = @(
        ".tools\vcpkg\installed\dynamic\x64-windows",
        ".tools\vcpkg\installed\static\x64-windows",
        ".tools\vcpkg\installed\static\x64-windows-static"
    )
    $ffmpegRoot = $ffmpegCandidates |
        ForEach-Object { Join-Path $workspaceRoot $_ } |
        Where-Object { Test-Path (Join-Path $_ "include\libavutil") } |
        Select-Object -First 1
    if ($ffmpegRoot) {
        $env:FFMPEG_DIR = $ffmpegRoot
    }
}

$rustWorkspaces = @(
    (Join-Path $workspaceRoot "snow-crates"),
    (Join-Path $workspaceRoot "snow-draw-engine")
)

if ($Workspace.Count -gt 0) {
    $rustWorkspaces = @($Workspace | ForEach-Object { (Resolve-Path (Join-Path $workspaceRoot $_)).Path })
}
foreach ($rustWorkspace in $rustWorkspaces) {
    Push-Location $rustWorkspace
    try {
        $selection = if ($Package.Count -eq 0) { @('--workspace') } else { @($Package | ForEach-Object { '-p'; $_ }) }
        $format = if ($Package.Count -eq 0) { @('--all') } else { $selection }
        $formatOptions = if ($Fix) { @() } else { @('--', '--check') }
        & cargo fmt @format @formatOptions
        if ($LASTEXITCODE -ne 0) { throw "rustfmt failed in $rustWorkspace" }
        & cargo check @selection --all-targets --all-features
        if ($LASTEXITCODE -ne 0) { throw "cargo check failed in $rustWorkspace" }
        & cargo clippy @selection --all-targets --all-features -- -D warnings
        if ($LASTEXITCODE -ne 0) { throw "Clippy failed in $rustWorkspace" }
    } finally { Pop-Location }
}
