[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'snow-shot-github-release.ps1')
function Require([bool]$Condition, [string]$Message) { if (-not $Condition) { throw $Message } }
function Must-Fail([scriptblock]$Action) {
    $failed = $false
    try { & $Action | Out-Null } catch { $failed = $true }
    Require $failed 'Expected operation to fail.'
}
$root = Join-Path ([IO.Path]::GetTempPath()) ("snow-github-tests-$([guid]::NewGuid().ToString('N'))")
$null = New-Item -ItemType Directory -Path $root
$global:SnowGitHubTestFailDownload = $false
$global:SnowGitHubTestRelease = $null
$global:SnowGitHubTestBytes = @{}
$global:SnowGitHubTestEvents = [Collections.Generic.List[string]]::new()
function global:gh {
    $arguments = @($args)
    $global:LASTEXITCODE = 0
    if ($arguments[0] -eq 'api') {
        if ($arguments[1] -like '*/commits/*') { return ('a' * 40) }
        # --slurp returns one array per API page.
        if ($global:SnowGitHubTestRelease) { return ConvertTo-Json -InputObject @(@($global:SnowGitHubTestRelease)) -Depth 10 -Compress }
        return '[[]]'
    }
    $command = $arguments[1]
    $global:SnowGitHubTestEvents.Add($command)
    switch ($command) {
        create {
            Require (-not $global:SnowGitHubTestRelease) 'Do not create a duplicate release.'
            $global:SnowGitHubTestRelease = @{ tag_name = $arguments[2]; draft = $true; prerelease = ($arguments -contains '--prerelease'); assets = @() }
            if ($arguments -contains '--notes-file') {
                $global:SnowGitHubTestRelease.body = [IO.File]::ReadAllText($arguments[[array]::IndexOf($arguments, '--notes-file') + 1])
            }
        }
        upload {
            $path = $arguments[3]
            $name = [IO.Path]::GetFileName($path)
            Require (-not $global:SnowGitHubTestBytes.ContainsKey($name)) 'Never overwrite an asset.'
            $global:SnowGitHubTestBytes[$name] = [IO.File]::ReadAllBytes($path)
            $global:SnowGitHubTestRelease.assets += @{ name = $name }
        }
        download {
            if ($global:SnowGitHubTestFailDownload) { throw 'Injected GitHub asset download failure.' }
            $name = $arguments[[array]::IndexOf($arguments, '--pattern') + 1]
            $directory = $arguments[[array]::IndexOf($arguments, '--dir') + 1]
            Require ($global:SnowGitHubTestBytes.ContainsKey($name)) "Asset missing: $name"
            [IO.File]::WriteAllBytes((Join-Path $directory $name), $global:SnowGitHubTestBytes[$name])
        }
        edit {
            Require ($global:SnowGitHubTestEvents.Contains('download')) 'Verify before publishing.'
            $global:SnowGitHubTestRelease.draft = $false
            $global:SnowGitHubTestLatest = $arguments -contains '--latest'
        }
        default { throw "Unexpected gh operation: $command" }
    }
}
try {
    $path = Join-Path $root 'package.zip'
    [IO.File]::WriteAllText($path, 'signed fixture')
    $assets = @{ 'package.zip' = $path }
    $verify = Join-Path $root 'verify'
    Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $assets $verify
    Require (-not $global:SnowGitHubTestRelease.draft -and $global:SnowGitHubTestLatest) 'Stable release becomes public and latest.'
    Require (($global:SnowGitHubTestEvents -join ',') -eq 'create,upload,download,edit') 'Upload/verify/publish ordering.'
    $global:SnowGitHubTestEvents.Clear()
    Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $assets $verify
    Require (($global:SnowGitHubTestEvents -join ',') -eq 'download,download') 'Identical retry makes no mutations.'
    $global:SnowGitHubTestEvents.Clear()
    Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $assets $verify -VerifyOnly
    Require (($global:SnowGitHubTestEvents -join ',') -eq 'download') 'Verification never mutates releases.'
    [IO.File]::WriteAllText($path, 'different bytes')
    Must-Fail { Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $assets $verify }
    Require (-not $global:SnowGitHubTestEvents.Contains('upload')) 'Conflicts rejected before upload.'
    $global:SnowGitHubTestRelease = $null
    $global:SnowGitHubTestBytes = @{}
    $global:SnowGitHubTestEvents.Clear()
    Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0-beta' $assets $verify
    Require ($global:SnowGitHubTestRelease.prerelease -and -not $global:SnowGitHubTestLatest) 'Beta never becomes latest.'
    $global:SnowGitHubTestRelease.prerelease = $false
    Must-Fail { Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0-beta' $assets $verify }

    $global:SnowGitHubTestRelease = $null
    $global:SnowGitHubTestBytes = @{}
    $global:SnowGitHubTestEvents.Clear()
    $global:SnowGitHubTestFailDownload = $true
    Must-Fail { Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $assets $verify }
    Require ($global:SnowGitHubTestRelease.draft -and -not $global:SnowGitHubTestEvents.Contains('edit')) 'Failed verification leaves a draft.'
    $global:SnowGitHubTestFailDownload = $false
    Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $assets $verify
    $missing = @{ 'missing.zip' = $path }
    Must-Fail { Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' $missing $verify }

    # Execute the real orchestration with isolated files and mocked
    # packaging/network/CLI boundaries. No production settings or server are used.
    $fixture = Join-Path $root 'repository'
    $fixtureScripts = Join-Path $fixture 'scripts'
    $build = Join-Path $fixture 'build'
    foreach ($directory in @($fixtureScripts, $build)) { $null = New-Item -ItemType Directory -Force -Path $directory }
    foreach ($name in @('publish-snow-shot-release.ps1','snow-shot-github-release.ps1','snow-shot-editions.ps1','snow-shot-native-validation.ps1')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $fixtureScripts
    }
    @'
function Get-SnowWindowsTarget {
    param($Architecture)
    $preset = if ($Architecture -eq 'arm64') { 'snow-shot-msvc-arm64-release' } else { 'snow-shot-msvc-release' }
    return [pscustomobject]@{ ReleasePreset = $preset }
}
'@ | Set-Content -LiteralPath (Join-Path $fixtureScripts 'snow-build-environment.ps1')
    @'
param($Version, $WebsiteDirectory)
Require ($Version -ceq '2.0.0' -and $WebsiteDirectory -ceq 'fixture-site') 'Forward the release website identity.'
Require ($global:SnowGitHubTestEvents.Contains('edit')) 'Deploy website after verified GitHub publication.'
$global:SnowGitHubTestEvents.Add('website')
'@ | Set-Content -LiteralPath (Join-Path $fixtureScripts 'publish-snow-shot-website.ps1')
    Set-Content -LiteralPath (Join-Path $fixture 'CMakeLists.txt') -Value 'set(SNOW_SHOT_VERSION "2.0.0")'
    foreach ($architecture in @('x64', 'arm64')) {
        foreach ($prefix in @('snow-shot', 'snow-shot-mini')) {
            $variants = if ($prefix -eq 'snow-shot-mini') { @('online','portable') } else { @('online','offline','portable') }
            foreach ($variant in $variants) {
                $suffix = if ($variant -eq 'portable') { '.zip' } else { '.exe' }
                $base = "$prefix-2.0.0-windows-$architecture-$variant"
                $package = Join-Path $build "$base$suffix"
                [IO.File]::WriteAllText($package, 'package')
                $bytes = (Get-Item -LiteralPath $package).Length
                $hash = (Get-FileHash $package).Hash.ToLowerInvariant()
                [IO.File]::WriteAllText("$package.sha256", "$hash  $base$suffix`n")
                $preset = if ($architecture -eq 'arm64') { 'snow-shot-msvc-arm64-release' } else { 'snow-shot-msvc-release' }
                $manifest = @{ PackageVersion = '2.0.0'; Variant = $variant; Preset = $preset; StaticCrt = $true; StaticQt = $true;
                    Architecture = $architecture; Installer = @{ Sha256 = $hash; Bytes = $bytes }; Archive = @{ Sha256 = $hash; Bytes = $bytes }; InstallFiles = @();
                    NativeValidationRequired = $false; NativeValidation = @{ Platform = "windows-$architecture"; HostPlatform = "windows-$architecture"; Passed = $true;
                        Artifacts = @(@{ Name = "$base$suffix"; Bytes = $bytes; Sha256 = $hash }) } }
                $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $build "$base.manifest.json")
            }
        }
    }
    $storeOutput = Join-Path $fixture 'artifacts/msix/2.0.0'
    $null = New-Item -ItemType Directory -Path $storeOutput -Force
    foreach ($name in @('snow-shot-2.0.0.0-windows-x64.msix',
            'snow-shot-2.0.0.0-windows-x64.msix.sha256', 'store-packages.manifest.json')) {
        [IO.File]::WriteAllText((Join-Path $storeOutput $name), 'reserved Store artifact')
    }
    function global:git { $global:LASTEXITCODE = 0; return ('a' * 40) }
    $global:SnowGitHubTestRelease = $null
    $global:SnowGitHubTestBytes = @{}
    $global:SnowGitHubTestEvents.Clear()
    & (Join-Path $fixtureScripts 'publish-snow-shot-release.ps1') -BuildDirectory $build -Arm64BuildDirectory $build -SkipBuild -SkipGitee
    Require ($global:SnowGitHubTestEvents[0] -eq 'create' -and $global:SnowGitHubTestEvents[-1] -eq 'edit') 'GitHub-only publication creates and verifies a draft before publishing.'
    Require ($global:SnowGitHubTestBytes.Count -eq 30) 'Publish all ten packages, ten checksums, and ten audit manifests.'
    Require (@($global:SnowGitHubTestBytes.Keys | Where-Object {
        $_ -match 'latest-version|update\.zip|sparkle'
    }).Count -eq 0) 'Updater feeds, update archives, and Sparkle files must not be published.'
    Require (@($global:SnowGitHubTestBytes.Keys | Where-Object {
        $_ -match '\.msix(?:\.sha256)?$|^store-packages\.manifest\.json$'
    }).Count -eq 0) 'Reserved Store packages and evidence must remain local during release publication.'
    $global:SnowGitHubTestEvents.Clear()
    & (Join-Path $fixtureScripts 'publish-snow-shot-release.ps1') -BuildDirectory $build -Arm64BuildDirectory $build -SkipBuild -AuditOnly -DeployWebsite -WebsiteDirectory 'fixture-site'
    Require (-not $global:SnowGitHubTestEvents.Contains('upload') -and -not $global:SnowGitHubTestEvents.Contains('edit')) 'AuditOnly never mutates GitHub.'
    Require (-not $global:SnowGitHubTestEvents.Contains('website')) 'AuditOnly never deploys the website.'
    Require ($global:SnowGitHubTestBytes.Count -eq 30) 'AuditOnly leaves published assets unchanged.'
    # Exercise the default two-channel orchestration with isolated local files.
    $notesPath = Join-Path $root 'notes.md'
    [IO.File]::WriteAllText($notesPath, "Detailed release notes.`n")
    $global:SnowGitHubTestNotes = [IO.File]::ReadAllText($notesPath)
    function global:python {
        $arguments = @($args)
        $global:LASTEXITCODE = 0
        Require ($arguments[0].EndsWith('publish-snow-shot-gitee-release.py')) 'Use the direct local Gitee publisher.'
        if ($arguments -contains '--check-auth') {
            Require (-not $global:SnowGitHubTestEvents.Contains('create')) 'Credentials must be checked before publishing.'
            $global:SnowGitHubTestEvents.Add('gitee-auth')
            return
        }
        Require (-not ($arguments -contains '--auditor') -and -not ($arguments -contains '--mini-auditor')) 'Never pass a compiled updater auditor to Gitee.'
        $manifest = Get-Content -Raw -LiteralPath $arguments[[array]::IndexOf($arguments, '--manifest') + 1] | ConvertFrom-Json
        Require ($manifest.body -ceq $global:SnowGitHubTestNotes) 'Both destinations use identical local notes.'
        Require (-not ($manifest.PSObject.Properties['sparkleReports'])) 'Local release manifest must not carry Sparkle reports.'
        Require ($manifest.sourceCommit -ceq ('a' * 40) -and $manifest.assets.Count -eq 30 -and $manifest.nativeValidation.Count -eq 10) 'Preserve the complete audited source, native proof, and asset contract.'
        foreach ($asset in $manifest.assets) {
            Require ($asset.name -cnotmatch 'latest-version|update\.zip') 'Updater artifacts are excluded from the Gitee manifest.'
            Require ((Get-FileHash -LiteralPath $asset.path).Hash.ToLowerInvariant() -ceq $asset.sha256) 'Gitee files must match local audited bytes.'
        }
        if ($arguments -contains '--prepare-homebrew') {
            Require (-not $global:SnowGitHubTestEvents.Contains('create')) 'Prepare distribution assets before GitHub mutations.'
            $global:SnowGitHubTestEvents.Add('gitee-prepare')
        } else {
            Require ($global:SnowGitHubTestEvents.Contains('edit')) 'Publish Gitee after GitHub has been verified and published.'
            Require ($global:SnowGitHubTestRelease.body -ceq $manifest.body) 'GitHub notes must equal local Gitee notes.'
            $global:SnowGitHubTestEvents.Add('gitee-publish')
        }
    }
    $global:SnowGitHubTestEvents.Clear()
    $global:SnowGitHubTestRelease = $null
    $global:SnowGitHubTestBytes = @{}
    & (Join-Path $fixtureScripts 'publish-snow-shot-release.ps1') -BuildDirectory $build -Arm64BuildDirectory $build -SkipBuild -ReleaseNotesPath $notesPath -DeployWebsite -WebsiteDirectory 'fixture-site'
    Require ($global:SnowGitHubTestEvents[0] -eq 'gitee-auth' -and $global:SnowGitHubTestEvents[-2] -eq 'gitee-publish' -and
        $global:SnowGitHubTestEvents[-1] -eq 'website') 'Website deployment follows verified publication to both release destinations.'
    $wrongNotesPath = Join-Path $root 'other-notes.md'
    [IO.File]::WriteAllText($wrongNotesPath, 'Different release notes.')
    Must-Fail { Publish-SnowGitHubRelease 'asupc/snow-shot' '2.0.0' @{ 'package.zip' = $path } $verify -NotesPath $wrongNotesPath }
    $global:SnowGitHubTestEvents.Clear()
    & (Join-Path $fixtureScripts 'publish-snow-shot-release.ps1') -WhatIf -DeployWebsite -WebsiteDirectory 'fixture-site'
    Require ($global:SnowGitHubTestEvents.Count -eq 0) 'WhatIf does not build, sign, or contact GitHub.'
    Must-Fail { & (Join-Path $fixtureScripts 'publish-snow-shot-release.ps1') -Operation Rollback }
    Write-Output 'PASS: GitHub release publication, retries, conflicts, classification, checksum verification, and dry runs.'
} finally {
    foreach ($name in @('gh','git','python')) { Remove-Item "Function:/$name" -ErrorAction SilentlyContinue }
    Remove-Variable -Scope Global -Name 'SnowGitHubTest*' -ErrorAction SilentlyContinue
    $resolved = [IO.Path]::GetFullPath($root)
    $temporary = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    if (-not $resolved.StartsWith($temporary, [StringComparison]::OrdinalIgnoreCase)) { throw 'Refusing to remove fixture outside temp.' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
