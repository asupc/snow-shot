[CmdletBinding()]
param([ValidateSet('Full', 'Mini')][string]$Edition = 'Full',
    [ValidateSet('x64', 'arm64')][string]$Architecture = 'x64')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'snow-shot-editions.ps1')
$product = Get-SnowShotEdition $Edition
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path $repo "build/release-symbol-tests-$([guid]::NewGuid().ToString('N'))"
$stage = Join-Path $root 'stage'
$bin = Join-Path $stage 'bin'
$null = New-Item -ItemType Directory -Path $bin
. (Join-Path $PSScriptRoot 'snow-build-environment.ps1')
$null = Set-SnowBuildEnvironment -Preset (Get-SnowWindowsTarget -Architecture $Architecture).ReleasePreset
$fixtureSource = Join-Path $root 'fixture.cpp'
[IO.File]::WriteAllText($fixtureSource, 'int main() { return 0; }' + [Environment]::NewLine)
& cl /nologo /std:c++20 /O2 /MT /Zi "/Fd:$root/compile.pdb" "/Fo:$root/fixture.obj" "/Fe:$bin/snow_shot.exe" `
    $fixtureSource /link /DEBUG "/PDB:$root/fixture.pdb" 
if ($LASTEXITCODE -ne 0) { throw 'Symbol fixture compilation failed.' }
# dumpbin reports the RSDS age in decimal. Raise the freshly linked pair's age
# to a multi-digit value so a hex misreading of the dumpbin field fails here.
$fixtureExe = [IO.File]::ReadAllBytes((Join-Path $bin 'snow_shot.exe'))
$rsdsOffset = -1
for ($i = 0; $i -lt $fixtureExe.Length - 16; $i++) {
    if ($fixtureExe[$i] -eq 0x52 -and $fixtureExe[$i + 1] -eq 0x53 -and
        $fixtureExe[$i + 2] -eq 0x44 -and $fixtureExe[$i + 3] -eq 0x53) { $rsdsOffset = $i; break }
}
if ($rsdsOffset -lt 0) { throw 'Fixture executable has no RSDS record.' }
[BitConverter]::GetBytes([uint32]10).CopyTo($fixtureExe, $rsdsOffset + 20)
[IO.File]::WriteAllBytes((Join-Path $bin 'snow_shot.exe'), $fixtureExe)
$fixturePdbPath = Join-Path $root 'fixture.pdb'
$fixturePdb = [IO.File]::ReadAllBytes($fixturePdbPath)
$guidBytes = [byte[]]::new(16)
[Array]::Copy($fixtureExe, $rsdsOffset + 4, $guidBytes, 0, 16)
$pdbAgeOffsets = @()
for ($i = 4; $i -le $fixturePdb.Length - 20; $i++) {
    $matchesGuid = $true
    for ($j = 0; $j -lt 16; $j++) {
        if ($fixturePdb[$i + $j] -ne $guidBytes[$j]) { $matchesGuid = $false; break }
    }
    if ($matchesGuid) { $pdbAgeOffsets += ($i - 4) }
}
if ($pdbAgeOffsets.Count -lt 1) { throw 'Fixture PDB identity stream was not found.' }
foreach ($pdbAgeOffset in $pdbAgeOffsets) {
    [BitConverter]::GetBytes([uint32]10).CopyTo($fixturePdb, $pdbAgeOffset)
}
[IO.File]::WriteAllBytes($fixturePdbPath, $fixturePdb)
if ($Edition -eq 'Mini') {
    Move-Item -LiteralPath (Join-Path $bin 'snow_shot.exe') -Destination (Join-Path $bin 'snow_shot_mini.exe')
}
& (Join-Path $PSScriptRoot 'collect-snow-shot-symbols.ps1') -BuildDirectory $root -InstallDirectory $stage -Architecture $Architecture -Edition $Edition
$archive = [IO.Compression.ZipFile]::OpenRead((Join-Path $root "$($product.Product)-symbols-windows-$Architecture.zip"))
try {
    $reader = [IO.StreamReader]::new($archive.GetEntry('manifest.json').Open())
    try { $manifest = $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
    if ($manifest.binaries.Count -ne 1 -or @($manifest.binaries | Where-Object { -not $_.pdb }).Count) {
        throw 'Symbol inventory is incomplete.'
    }
    if ($manifest.product -cne $product.Product -or
        $null -eq $archive.GetEntry("$($product.Executable)/$($product.Executable).exe")) {
        throw 'Symbols archive has the wrong edition identity.'
    }
} finally { $archive.Dispose() }
Write-Output "PASS: matching release PDB for $($product.Executable)"

# A missing or mismatched app/helper PDB must still stop a release.
Move-Item -LiteralPath (Join-Path $root 'fixture.pdb') -Destination (Join-Path $root 'saved-fixture.pdb')
$rejected = $false
try { & (Join-Path $PSScriptRoot 'collect-snow-shot-symbols.ps1') -BuildDirectory $root -InstallDirectory $stage -Architecture $Architecture -Edition $Edition }
catch { $rejected = $true }
if (-not $rejected) { throw 'Missing release PDB was accepted.' }
Write-Output 'PASS: missing app PDB is rejected'
