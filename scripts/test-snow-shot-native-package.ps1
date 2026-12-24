#Requires -Version 7.0
[CmdletBinding()]
param(
    [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64',
    [string]$BuildDirectory,
    [string]$OutputDirectory,
    [switch]$FunctionsOnly
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'snow-build-environment.ps1')

function Expand-SnowNativePackage {
    param([Parameter(Mandatory)][string]$ArchivePath, [Parameter(Mandatory)]$Manifest,
        [Parameter(Mandatory)][string]$Destination)
    $descriptor = $Manifest.Archive
    if (-not $descriptor -or $descriptor.Path -cne [IO.Path]::GetFileName($ArchivePath) -or
        $descriptor.Bytes -ne (Get-Item -LiteralPath $ArchivePath).Length -or
        $descriptor.Sha256 -cne (Get-FileHash -LiteralPath $ArchivePath -Algorithm SHA256).Hash.ToLowerInvariant()) {
        throw 'The package archive differs from its audited bytes.'
    }
    $inventory = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($file in $Manifest.InstallFiles) {
        $name = $file.Path.Replace('\', '/')
        if (-not $name -or $name.StartsWith('/') -or $name.Contains(':') -or
            @($name.Split('/') | Where-Object { $_ -in @('', '.', '..') }).Count -or
            $file.Bytes -lt 0 -or $file.Bytes -gt 1GB -or $file.Sha256 -cnotmatch '^[0-9a-f]{64}$' -or
            -not $inventory.TryAdd($name, $file)) { throw 'Unsafe or invalid package file inventory.' }
    }
    if ($inventory.Count -eq 0 -or $inventory.Count -gt 10000) { throw 'Invalid package inventory size.' }
    if (-not (Test-Path -LiteralPath $Destination)) { $null = New-Item -ItemType Directory -Path $Destination -Force }
    $directory = Get-Item -LiteralPath $Destination
    if (-not $directory.PSIsContainer -or @(Get-ChildItem -LiteralPath $Destination -Force).Count) {
        throw 'Native package validation requires an empty extraction directory.'
    }
    for ($ancestor = $directory; $null -ne $ancestor; $ancestor = $ancestor.Parent) {
        if ($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Native validation may not traverse links.' }
    }
    $zip = [IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        if ($zip.Entries.Count -ne $inventory.Count) { throw 'Package ZIP entry count differs from its inventory.' }
        $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach ($entry in $zip.Entries) {
            $unixType = ($entry.ExternalAttributes -shr 16) -band 0xf000
            if (-not $inventory.ContainsKey($entry.FullName) -or -not $seen.Add($entry.FullName) -or
                $unixType -notin @(0, 0x8000) -or ($entry.ExternalAttributes -band 0x410)) {
                throw 'Unsafe or duplicate package archive entry.'
            }
            $file = $inventory[$entry.FullName]
            if ($entry.FullName -cne $file.Path.Replace('\', '/') -or $entry.Length -ne $file.Bytes) {
                throw 'Package entry name or size differs from its inventory.'
            }
            $input = $entry.Open()
            try { $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($input)).ToLowerInvariant() }
            finally { $input.Dispose() }
            if ($hash -cne $file.Sha256) { throw 'Package entry hash differs from its inventory.' }
        }
        foreach ($entry in $zip.Entries) {
            $path = Join-Path $Destination $entry.FullName
            $null = New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force
            $input = $entry.Open()
            $output = [IO.File]::Open($path, [IO.FileMode]::CreateNew)
            try { $input.CopyTo($output) } finally { $output.Dispose(); $input.Dispose() }
        }
    } finally { $zip.Dispose() }
}

function Invoke-SnowNativePackageProbe {
    param([Parameter(Mandatory)][string]$Stage, [Parameter(Mandatory)][string]$Product,
        [Parameter(Mandatory)][string]$TargetArchitecture, [Parameter(Mandatory)][string]$Version)
    if ((Get-SnowWindowsHostArchitecture) -cne $TargetArchitecture) {
        throw "Native package validation requires a native windows-$TargetArchitecture host."
    }
    foreach ($binary in Get-ChildItem -LiteralPath $Stage -Recurse -File | Where-Object { $_.Extension -in @('.exe', '.dll') }) {
        Assert-SnowPeArchitecture -Path $binary.FullName -Architecture $TargetArchitecture
    }
    $executable = if ($Product -eq 'snow-shot-mini') { 'snow_shot_mini' } else { 'snow_shot' }
    $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $Stage "bin/$executable.exe"))
    $start.ArgumentList.Add('--distribution-probe')
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    try {
        $null = $process.Start()
        $output = $process.StandardOutput.ReadToEndAsync()
        if (-not $process.WaitForExit(30000)) { $process.Kill(); throw 'Packaged native executable probe timed out.' }
        $identityText = $output.GetAwaiter().GetResult()
        if ($process.ExitCode -ne 0) { throw "Packaged native executable probe failed: $executable" }
        $null = $identityText | ConvertFrom-Json
    } finally { $process.Dispose() }
}

function Write-SnowNativePackageProof {
    param([Parameter(Mandatory)][string]$ArtifactPath, [Parameter(Mandatory)][string]$Platform,
        [Parameter(Mandatory)][string]$Directory)
    $proof = [ordered]@{ Platform = $Platform; HostPlatform = $Platform; Passed = $true
        Artifacts = @([ordered]@{ Name = [IO.Path]::GetFileName($ArtifactPath)
            Bytes = (Get-Item -LiteralPath $ArtifactPath).Length
            Sha256 = (Get-FileHash -LiteralPath $ArtifactPath -Algorithm SHA256).Hash.ToLowerInvariant() }) }
    $path = Join-Path $Directory "$([IO.Path]::GetFileName($ArtifactPath)).native-validation.json"
    $proof | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
    Write-Output "Native package validation: $path"
}

if ($FunctionsOnly) { return }
$target = Get-SnowWindowsTarget -Architecture $Architecture
if ($target.HostArchitecture -cne $Architecture) { throw "Native package validation requires a $($target.Platform) host." }
if (-not $BuildDirectory) { $BuildDirectory = Join-Path $script:SnowRepoRoot "build/$($target.ReleasePreset)" }
$buildRoot = (Resolve-Path -LiteralPath $BuildDirectory).Path
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $buildRoot 'native-validation' }
$proofRoot = [IO.Path]::GetFullPath($OutputDirectory)
$null = New-Item -ItemType Directory -Path $proofRoot -Force
$version = [regex]::Match((Get-Content -LiteralPath (Join-Path $script:SnowRepoRoot 'CMakeLists.txt') -Raw),
    'set\(SNOW_SHOT_VERSION "([^"]+)"\)').Groups[1].Value
$work = Join-Path $buildRoot ("native-package-test-" + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $work
$validated = @{}
$installers = @()
try {
    foreach ($product in @('snow-shot', 'snow-shot-mini')) {
        $variants = if ($product -eq 'snow-shot-mini') { @('online', 'portable') } else { @('online', 'offline', 'portable') }
        foreach ($variant in $variants) {
            $base = "$product-$version-$($target.Platform)-$variant"
            $archiveBase = if ($variant -eq 'portable') { $base } else { "$base-update" }
            $manifest = Get-Content -LiteralPath (Join-Path $buildRoot "$archiveBase.manifest.json") -Raw | ConvertFrom-Json
            if ($manifest.Architecture -cne $Architecture -or $manifest.PackageVersion -cne $version -or $manifest.Variant -cne $variant) {
                throw 'Native package manifest identity differs from this release.'
            }
            $archive = Join-Path $buildRoot "$archiveBase.zip"
            $stage = Join-Path $work $archiveBase
            Expand-SnowNativePackage -ArchivePath $archive -Manifest $manifest -Destination $stage
            Invoke-SnowNativePackageProbe -Stage $stage -Product $product -TargetArchitecture $Architecture -Version $version
            $validated[$archiveBase] = $manifest
            if ($variant -ne 'portable') { $installers += @{ Base = $base; Product = $product; Variant = $variant } }
        }
    }
    # Installer and archive are produced from the same audited stage. Bind the
    # installer proof to those exact owned bytes without altering a live install.
    foreach ($installer in $installers) {
        $manifest = Get-Content -LiteralPath (Join-Path $buildRoot "$($installer.Base).manifest.json") -Raw | ConvertFrom-Json
        $update = $validated["$($installer.Base)-update"]
        if ($manifest.Architecture -cne $Architecture -or $manifest.PackageVersion -cne $version -or
            $manifest.Variant -cne $installer.Variant -or
            ($manifest.InstallFiles | ConvertTo-Json -Depth 8 -Compress) -cne ($update.InstallFiles | ConvertTo-Json -Depth 8 -Compress)) {
            throw 'Installer payload inventory differs from the natively tested update ZIP.'
        }
        $path = Join-Path $buildRoot "$($installer.Base).exe"
        if ($manifest.Installer.Path -cne [IO.Path]::GetFileName($path) -or
            $manifest.Installer.Bytes -ne (Get-Item -LiteralPath $path).Length -or
            $manifest.Installer.Sha256 -cne (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()) {
            throw 'Installer differs from its final audited bytes.'
        }
    }
    # Emit proof only after all editions and variants have passed validation.
    foreach ($archiveBase in $validated.Keys) {
        Write-SnowNativePackageProof -ArtifactPath (Join-Path $buildRoot "$archiveBase.zip") -Platform $target.Platform -Directory $proofRoot
    }
    foreach ($installer in $installers) {
        Write-SnowNativePackageProof -ArtifactPath (Join-Path $buildRoot "$($installer.Base).exe") -Platform $target.Platform -Directory $proofRoot
    }
} finally {
    $resolved = [IO.Path]::GetFullPath($work)
    if (-not $resolved.StartsWith($buildRoot.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Unsafe native package test cleanup directory.'
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
