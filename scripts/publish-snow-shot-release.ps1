[CmdletBinding(SupportsShouldProcess)]
param(
    [ValidateSet('Publish', 'Verify')][string]$Operation = 'Publish',
    [ValidatePattern('^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$')][string]$GitHubRepository = 'asupc/snow-shot',
    [string]$Version = '',
    [string]$BuildDirectory = 'build/snow-shot-msvc-release',
    [string]$Arm64BuildDirectory = 'build/snow-shot-msvc-arm64-release',
    [string]$NativeValidationDirectory = '',
    [switch]$SkipArm64NativeValidation,
    [switch]$SkipBuild,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9.-]*$')][string]$MacHost,
    [ValidatePattern('^[A-Za-z0-9_-]+$')][string]$MacUser,
    [ValidateRange(1, 65535)][int]$MacPort = 22,
    [string]$MacIdentityFile,
    [string]$MacKnownHostsFile,
    [string]$MacProjectDirectory,
    [ValidateNotNullOrEmpty()][ValidateSet('arm64', 'x64')][string[]]$MacArchitectures = @('arm64', 'x64'),
    [switch]$AuditOnly,
    [string]$ReleaseNotesPath,
    [switch]$SkipGitee,
    [switch]$DeployWebsite,
    [string]$WebsiteDirectory = 'D:/snow-apps-site',
    [ValidateRange(1, 256)][int]$Parallelism = 4
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($AuditOnly -and $Operation -ne 'Publish') { throw 'AuditOnly can only be used with Publish.' }
. (Join-Path $PSScriptRoot 'snow-shot-github-release.ps1')
. (Join-Path $PSScriptRoot 'snow-shot-editions.ps1')
. (Join-Path $PSScriptRoot 'snow-shot-native-validation.ps1')
. (Join-Path $PSScriptRoot 'snow-build-environment.ps1')
$repo = Split-Path -Parent $PSScriptRoot
$buildDirectories = @{}
foreach ($architecture in @('x64', 'arm64')) {
    $directory = if ($architecture -eq 'x64') { $BuildDirectory } else { $Arm64BuildDirectory }
    if (-not [IO.Path]::IsPathRooted($directory)) { $directory = Join-Path $repo $directory }
    $buildDirectories[$architecture] = [IO.Path]::GetFullPath($directory)
}
$sourceVersion = [regex]::Match((Get-Content -Raw (Join-Path $repo 'CMakeLists.txt')), 'set\(SNOW_SHOT_VERSION "([^"]+)"\)').Groups[1].Value
if (-not $Version) { $Version = $sourceVersion }
if ($Version -cne $sourceVersion) { throw 'The requested version must match SNOW_SHOT_VERSION in CMakeLists.txt.' }
if ($MacHost) {
    if (-not $MacProjectDirectory) { throw 'MacProjectDirectory is required with MacHost.' }
    if (-not $MacUser) { throw 'MacUser is required with MacHost.' }
    if ($MacProjectDirectory -notmatch '^/[A-Za-z0-9_./-]+$' -or $MacProjectDirectory.Contains('..')) {
        throw 'MacProjectDirectory must be an absolute POSIX path without spaces or traversal.'
    }
} elseif ($MacProjectDirectory) { throw 'MacHost is required with MacProjectDirectory.' }
$MacArchitectures = @($MacArchitectures | ForEach-Object { $_.ToLowerInvariant() })
if (@($MacArchitectures | Select-Object -Unique).Count -ne $MacArchitectures.Count) {
    throw 'MacArchitectures must not contain duplicate architectures.'
}
$macPackages = @(if ($MacHost) {
    foreach ($macArchitecture in $MacArchitectures) {
        $assetArchitecture = if ($macArchitecture -eq 'arm64') { 'arm64' } else { 'x86_64' }
        $products = if ($macArchitecture -eq 'arm64') { @('snow-shot', 'snow-shot-mini') } else { @('snow-shot') }
        foreach ($product in $products) {
            [pscustomobject]@{ Product = $product; Architecture = $macArchitecture; AssetArchitecture = $assetArchitecture }
        }
    }
})
$destinations = if ($SkipGitee -or $Operation -eq 'Verify') { 'GitHub' } else { 'GitHub and Gitee' }
if (-not $PSCmdlet.ShouldProcess("Snow Shot $Version on $destinations", $Operation)) {
    foreach ($architecture in @('x64', 'arm64')) {
        foreach ($edition in @('Full', 'Mini')) {
            $product = Get-SnowShotEdition $edition $architecture
            foreach ($variant in $product.Variants) {
                $base = "$($product.Product)-$Version-windows-$architecture-$variant"
                $suffixes = if ($variant -eq 'portable') { @('.zip') } else { @('.exe') }
                $suffixes | ForEach-Object { Write-Output "$base$_"; Write-Output "$base$_.sha256"; Write-Output "$base.manifest.json" }
            }
        }
    }
    foreach ($package in $macPackages) {
        $name = "$($package.Product)-$Version-macos-$($package.AssetArchitecture).dmg"
        Write-Output $name
        Write-Output "$name.sha256"
    }
    if ($MacHost) { Write-Output 'install-snow-shot-macos.sh' }
    if ($DeployWebsite -and $Operation -eq 'Publish' -and -not $AuditOnly) {
        Write-Output "Then commit/push, build and deploy website $Version from $WebsiteDirectory."
    }
    return
}
if ($Operation -eq 'Publish' -and -not $AuditOnly -and -not $SkipGitee) {
    if (-not $ReleaseNotesPath -or -not (Test-Path -LiteralPath $ReleaseNotesPath -PathType Leaf)) {
        throw 'ReleaseNotesPath is required to publish identical detailed notes on GitHub and Gitee.'
    }
    $ReleaseNotesPath = (Resolve-Path -LiteralPath $ReleaseNotesPath).Path
    & python (Join-Path $PSScriptRoot 'publish-snow-shot-gitee-release.py') --check-auth
    if ($LASTEXITCODE -ne 0) { throw 'Local Gitee authentication failed before packaging.' }
}
if ($Operation -eq 'Verify') {
    $release = Get-SnowGitHubRelease $GitHubRepository $Version
    if (-not $release -or $release.draft) { throw 'Expected a published GitHub release.' }
    $verifyDirectory = Join-Path $repo "artifacts/github-verify-$([guid]::NewGuid().ToString('N'))"
    $verifiedMacPackages = @{}
    foreach ($architecture in @(Get-SnowShotReleaseArchitectures $release $Version)) {
        foreach ($edition in @(Get-SnowShotReleaseEditions $release $Version)) {
            $product = Get-SnowShotEdition $edition $architecture
            foreach ($variant in $product.Variants) {
                $suffix = if ($variant -eq 'portable') { '.zip' } else { '.exe' }
                $base = "$($product.Product)-$Version-windows-$architecture-$variant"
                $name = "$base$suffix"
                $download = Get-SnowGitHubAsset $GitHubRepository $Version $name $verifyDirectory
                $checksum = Get-SnowGitHubAsset $GitHubRepository $Version "$name.sha256" $verifyDirectory
                $expected = ((Get-Content -Raw $checksum).Trim() -split '\s+')[0]
                if ($expected -notmatch '^[a-fA-F0-9]{64}$' -or
                    (Get-FileHash $download -Algorithm SHA256).Hash.ToLowerInvariant() -cne $expected.ToLowerInvariant()) {
                    throw "GitHub package checksum failed: $name"
                }
            }
            foreach ($arch in @('arm64', 'x86_64')) {
                $name = "$($product.Product)-$Version-macos-$arch.dmg"
                if (@($release.assets | Where-Object { $_.name -ceq $name }).Count -eq 0) { continue }
                if ($verifiedMacPackages.ContainsKey($name)) { continue }
                $image = Get-SnowGitHubAsset $GitHubRepository $Version $name $verifyDirectory
                $checksum = Get-SnowGitHubAsset $GitHubRepository $Version "$name.sha256" $verifyDirectory
                $expected = ((Get-Content -Raw $checksum).Trim() -split '\s+')[0]
                if ($expected -notmatch '^[a-fA-F0-9]{64}$' -or
                    (Get-FileHash $image -Algorithm SHA256).Hash.ToLowerInvariant() -cne $expected.ToLowerInvariant()) {
                    throw "GitHub macOS checksum failed: $name"
                }
                $verifiedMacPackages[$name] = $true
            }
        }
    }
    Write-Output "Verified GitHub package checksums for $Version."
    return
}
if (-not [IO.Path]::IsPathRooted($BuildDirectory)) { $BuildDirectory = Join-Path $repo $BuildDirectory }
$BuildDirectory = [IO.Path]::GetFullPath($BuildDirectory)
$transaction = [guid]::NewGuid().ToString('N')
$releaseDirectory = Join-Path $repo "artifacts/publish-$transaction"
$null = New-Item -ItemType Directory -Path (Join-Path $releaseDirectory 'setup')
$macJob = $null
try {
    if ($MacHost) {
        $macParameters = @{ MacHost = $MacHost; MacUser = $MacUser; MacPort = $MacPort;
            MacIdentityFile = $MacIdentityFile; MacKnownHostsFile = $MacKnownHostsFile;
            MacProjectDirectory = $MacProjectDirectory; Version = $Version; Parallelism = $Parallelism;
            OutputDirectory = (Join-Path $releaseDirectory 'setup'); SkipBuild = [bool]$SkipBuild }
        $macJob = Start-Job -ScriptBlock {
            param($script, $parameters, $architectures)
            $ErrorActionPreference = 'Stop'
            # The remote checkout serializes release builds. Keep both macOS
            # architectures inside one job while Windows packages concurrently.
            $source = $null
            foreach ($architecture in $architectures) {
                $parameters.Architecture = $architecture
                & $script @parameters
                $metadataBase = if ($architecture -eq 'arm64') { 'macos-build' } else { 'macos-x64-build' }
                $packaged = Get-Content -Raw (Join-Path $parameters.OutputDirectory "$metadataBase.json") | ConvertFrom-Json
                if ($source -and ($source.commit -cne $packaged.source.commit -or
                    $source.workingTreeSha256 -cne $packaged.source.workingTreeSha256)) {
                    throw 'macOS architectures were packaged from different source checkouts.'
                }
                $source = $packaged.source
            }
        } -ArgumentList (Join-Path $PSScriptRoot 'package-snow-shot-remote-macos.ps1'), $macParameters, $MacArchitectures
        Write-Output "macOS packaging ($($MacArchitectures -join ', ')) runs alongside Windows. Logs: $releaseDirectory/setup/macos*-build.log"
    }
    if (-not $SkipBuild) {
        foreach ($architecture in @('x64', 'arm64')) {
            & (Join-Path $PSScriptRoot 'package-snow-shot.ps1') -Architecture $architecture -BuildDirectory $buildDirectories[$architecture] -Parallelism $Parallelism
            if ($LASTEXITCODE -ne 0) { throw "Packaging failed for $architecture." }
        }
    }
} finally {
    # Join even if Windows fails: do not leave an unattended SSH packaging process.
    if ($macJob) {
        try {
            $macJob | Wait-Job | Receive-Job -ErrorAction Stop
            if ($macJob.State -ne 'Completed') { throw "macOS packaging failed; see $releaseDirectory/setup/macos*-build.log" }
        } finally { Remove-Job $macJob }
    }
}
if ($MacHost) {
    # Normalize Git's Windows line endings: this file is executed by Apple's Bash.
    $installer = (Get-Content -Raw (Join-Path $PSScriptRoot 'install-snow-shot-macos.sh')).Replace("`r`n", "`n")
    [IO.File]::WriteAllText((Join-Path $releaseDirectory 'setup/install-snow-shot-macos.sh'), $installer, [Text.UTF8Encoding]::new($false))
}
$githubAssets = @{}
$nativeValidation = @()
$githubDirectory = Join-Path $releaseDirectory 'github-assets'
$null = New-Item -ItemType Directory -Force -Path $githubDirectory
foreach ($architecture in @('x64', 'arm64')) {
    $archBuildDirectory = $buildDirectories[$architecture]
    $releasePreset = (Get-SnowWindowsTarget -Architecture $architecture).ReleasePreset
    foreach ($edition in @('Full', 'Mini')) {
        $product = Get-SnowShotEdition $edition $architecture
        foreach ($variant in $product.Variants) {
            $suffix = if ($variant -eq 'portable') { '.zip' } else { '.exe' }
            $base = "$($product.Product)-$Version-windows-$architecture-$variant"
            $source = Join-Path $archBuildDirectory "$base$suffix"
            $manifestPath = Join-Path $archBuildDirectory "$base.manifest.json"
            $manifest = Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
            if ($manifest.PackageVersion -cne $Version -or $manifest.Variant -cne $variant) { throw 'Mixed package versions or variants.' }
            if ($variant -ne 'portable' -and ($manifest.Preset -cne $releasePreset -or
                -not $manifest.StaticCrt -or -not $manifest.StaticQt -or $manifest.Architecture -cne $architecture)) {
                throw 'Only audited static Windows release installers may be published.'
            }
            $descriptor = if ($variant -eq 'portable') { $manifest.Archive } else { $manifest.Installer }
            $hash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant()
            if ($hash -cne $descriptor.Sha256 -or (Get-Item -LiteralPath $source).Length -ne $descriptor.Bytes) { throw 'Package audit manifest mismatch.' }
            $nativeValidation += Assert-SnowShotNativeValidation -Manifest $manifest -ArtifactPath $source -Platform "windows-$architecture" -ProofDirectory $NativeValidationDirectory -SkipArm64NativeValidation:$SkipArm64NativeValidation
            $githubPackage = Join-Path $githubDirectory "$base$suffix"
            Copy-Item -LiteralPath $source -Destination $githubPackage
            $githubAssets["$base$suffix"] = $githubPackage
            $githubManifest = Join-Path $githubDirectory "$base.manifest.json"
            Copy-Item -LiteralPath $manifestPath -Destination $githubManifest
            $githubAssets["$base.manifest.json"] = $githubManifest
            $sum = (Get-Content -Raw -LiteralPath "$source.sha256").Trim() -split '\s+'
            if ($sum[0].ToLowerInvariant() -cne $hash) { throw 'Package checksum sidecar mismatch.' }
            [IO.File]::WriteAllText("$githubPackage.sha256", "$hash  $base$suffix`n", [Text.UTF8Encoding]::new($false))
            $githubAssets["$base$suffix.sha256"] = "$githubPackage.sha256"
        }
    }
}
if ($AuditOnly) {
    Write-Output "Audited Snow Shot $Version without staging or publishing. Local release staging: $releaseDirectory"
    return
}
if ($MacHost) {
    foreach ($package in $macPackages) {
        $prefix = $package.Product
        $assetArchitecture = $package.AssetArchitecture
        $name = "$prefix-$Version-macos-$assetArchitecture.dmg"
        $path = Join-Path $releaseDirectory $name
        Copy-Item -LiteralPath (Join-Path $releaseDirectory "setup/${prefix}_macos-$assetArchitecture.dmg") -Destination $path
        $hash = (Get-FileHash $path -Algorithm SHA256).Hash.ToLowerInvariant()
        [IO.File]::WriteAllText("$path.sha256", "$hash  $name`n", [Text.UTF8Encoding]::new($false))
        $githubAssets[$name] = $path
        $githubAssets["$name.sha256"] = "$path.sha256"
    }
    $githubAssets['install-snow-shot-macos.sh'] = Join-Path $releaseDirectory 'setup/install-snow-shot-macos.sh'
}
# The remote tag must refer to this checkout, including when reusing a CI draft.
$head = (& git -C $repo rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0) { throw 'Cannot resolve source commit.' }
$tag = "v${Version}_snow-shot"
$tagCommit = (Invoke-SnowGitHub @('api', "repos/$GitHubRepository/commits/$tag", '--jq', '.sha')).Trim()
if ($tagCommit -cne $head) { throw 'GitHub release tag does not match the audited source checkout.' }
$localManifestPath = Join-Path $releaseDirectory 'local-release.json'
if (-not $SkipGitee) {
    # Preserve every local audit input for retries. GitHub receives the full asset
    # set; the Gitee publisher selects only installer and portable downloads.
    $descriptors = foreach ($name in $githubAssets.Keys) {
        $path = Join-Path $githubDirectory $name
        if ([IO.Path]::GetFullPath($githubAssets[$name]) -cne [IO.Path]::GetFullPath($path)) {
            Copy-Item -LiteralPath $githubAssets[$name] -Destination $path
        }
        @{ name = $name; path = $path; size = (Get-Item -LiteralPath $path).Length;
            sha256 = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
    @{ schema = 1; tag = $tag; sourceCommit = $head; title = "Snow Shot $Version"; nativeValidation = $nativeValidation;
        body = [IO.File]::ReadAllText($ReleaseNotesPath); assets = @($descriptors) } |
        ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $localManifestPath -Encoding utf8NoBOM
    $validationArguments = @(if ($SkipArm64NativeValidation) { '--skip-arm64-native-validation' })
    & python (Join-Path $PSScriptRoot 'publish-snow-shot-gitee-release.py') --manifest $localManifestPath --prepare-homebrew @validationArguments
    if ($LASTEXITCODE -ne 0) { throw 'Local distribution preparation failed before publication.' }
    $localRelease = Get-Content -Raw -LiteralPath $localManifestPath | ConvertFrom-Json
    $githubAssets = @{}
    foreach ($asset in $localRelease.assets) { $githubAssets[$asset.name] = $asset.path }
}
Publish-SnowGitHubRelease $GitHubRepository $Version $githubAssets (Join-Path $releaseDirectory 'verify-github') -NotesPath $ReleaseNotesPath
if (-not $SkipGitee) {
    & python (Join-Path $PSScriptRoot 'publish-snow-shot-gitee-release.py') --manifest $localManifestPath @validationArguments
    if ($LASTEXITCODE -ne 0) { throw "Local Gitee publication failed. Retry with the audited manifest: $localManifestPath" }
}
Write-Output "Published and verified Snow Shot $Version on $destinations."
if ($DeployWebsite) {
    & (Join-Path $PSScriptRoot 'publish-snow-shot-website.ps1') -Version $Version -WebsiteDirectory $WebsiteDirectory
}
