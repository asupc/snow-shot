#Requires -Version 7.0
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'snow-build-environment.ps1')
. (Join-Path $PSScriptRoot 'test-snow-shot-native-package.ps1') -FunctionsOnly
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path $repo ("build/arm64-packaging-tests-" + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $root

function New-TestPe([string]$Path, [int]$Machine) {
    $bytes = [byte[]]::new(128)
    [BitConverter]::GetBytes([uint16]0x5a4d).CopyTo($bytes, 0)
    [BitConverter]::GetBytes([uint32]64).CopyTo($bytes, 0x3c)
    [BitConverter]::GetBytes([uint32]0x4550).CopyTo($bytes, 64)
    [BitConverter]::GetBytes([uint16]$Machine).CopyTo($bytes, 68)
    [IO.File]::WriteAllBytes($Path, $bytes)
}

try {
    foreach ($case in @('valid', 'entry-hash', 'traversal', 'symlink', 'nonempty')) {
        $archivePath = Join-Path $root "native-$case.zip"
        $payload = [Text.Encoding]::UTF8.GetBytes('native archive fixture')
        $name = if ($case -eq 'traversal') { '../escape' } else { 'bin/fixture.txt' }
        $stream = [IO.File]::Open($archivePath, [IO.FileMode]::CreateNew)
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            $entry = $zip.CreateEntry($name)
            if ($case -eq 'symlink') { $entry.ExternalAttributes = -1577058304 }
            $output = $entry.Open()
            try { $output.Write($payload) } finally { $output.Dispose() }
        } finally { $zip.Dispose(); $stream.Dispose() }
        $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($payload)).ToLowerInvariant()
        if ($case -eq 'entry-hash') { $hash = '0' * 64 }
        $manifest = [pscustomobject]@{
            Archive = [pscustomobject]@{ Path = [IO.Path]::GetFileName($archivePath); Bytes = (Get-Item $archivePath).Length
                Sha256 = (Get-FileHash $archivePath -Algorithm SHA256).Hash.ToLowerInvariant() }
            InstallFiles = @([pscustomobject]@{ Path = $name; Bytes = $payload.Length; Sha256 = $hash })
        }
        $destination = Join-Path $root "native-$case"
        $null = New-Item -ItemType Directory -Path $destination
        if ($case -eq 'nonempty') { [IO.File]::WriteAllText((Join-Path $destination 'keep.txt'), 'preserved') }
        $rejected = $false
        try { Expand-SnowNativePackage -ArchivePath $archivePath -Manifest $manifest -Destination $destination }
        catch { $rejected = $true }
        if ($case -eq 'valid') {
            if ($rejected -or [IO.File]::ReadAllText((Join-Path $destination $name)) -cne 'native archive fixture') {
                throw 'Valid native package extraction failed.'
            }
        } else {
            $count = if ($case -eq 'nonempty') { 1 } else { 0 }
            if (-not $rejected -or @(Get-ChildItem -LiteralPath $destination -Recurse -File).Count -ne $count) {
                throw 'Native package extraction accepted unsafe bytes or changed files before completing validation.'
            }
        }
        Write-Output "PASS: native-extraction/$case"
    }
    $hostArchitecture = Get-SnowWindowsHostArchitecture
    $hostMachine = if ($hostArchitecture -eq 'arm64') { 0xaa64 } else { 0x8664 }
    $crossArchitecture = if ($hostArchitecture -ceq 'arm64') { 'x64' } else { 'arm64' }
    $peStage = Join-Path $root 'architecture-gate'
    $null = New-Item -ItemType Directory -Path (Join-Path $peStage 'bin') -Force
    New-TestPe (Join-Path $peStage 'bin/snow_shot.exe') $hostMachine
    $rejected = $false
    try { Invoke-SnowNativePackageProbe -Stage $peStage -Product snow-shot -TargetArchitecture $crossArchitecture -Version '1.2.3' }
    catch { $rejected = $_.Exception.Message -like 'Native package validation requires a native*' }
    if (-not $rejected) { throw 'Cross-host native package probe executed or accepted a foreign host.' }
    Write-Output 'PASS: cross-host native package probe rejects before target execution'
    New-TestPe (Join-Path $peStage 'bin/crashpad_handler.exe') $(if ($hostMachine -eq 0xaa64) { 0x8664 } else { 0xaa64 })
    $rejected = $false
    try { Invoke-SnowNativePackageProbe -Stage $peStage -Product snow-shot -TargetArchitecture $hostArchitecture -Version '1.2.3' }
    catch { $rejected = $_.Exception.Message -like 'Expected * PE machine*' }
    if (-not $rejected) { throw 'Native package probe accepted a binary with the opposite PE machine.' }
    Write-Output 'PASS: native package probe rejects opposite-architecture staged PE images'
} finally {
    $resolved = [IO.Path]::GetFullPath($root)
    $allowed = [IO.Path]::GetFullPath((Join-Path $repo 'build')).TrimEnd('\') + '\'
    if (-not $resolved.StartsWith($allowed, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe test cleanup directory.' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
