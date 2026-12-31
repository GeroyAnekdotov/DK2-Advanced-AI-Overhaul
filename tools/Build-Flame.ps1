# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.

<#
.SYNOPSIS
Builds clean Flame or AAO with the local x86 toolchain.
.DESCRIPTION
Requires PowerShell, Git, the portable VS 2022 and SDK in tools/local/msvc,
and Python, CMake, Ninja, Capstone in tools/local/python. Variant selects a
source checkout. Creates an unversioned build cache and install tree under
builds, plus a unique transcript under logs. TestDiagnostics also builds the
AAO log test driver and the native AI equivalence test (aao_recon_test).
Errors terminate the command.

Without -Internal the AAO build is the one for players: it has no development instrumentation
(src\instrumentation_none.cpp), and its record names no source of one. With -Internal (variant aao only) the build
links the instrumentation of src\internal, which is not part of the public source; it is made in
builds\work-aao-internal, its BUILD_INFO.txt says instrumentation=internal, and it is never released. The sources
both builds share are compiled without any knowledge of the choice.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateSet('reference', 'aao')]
    [string] $Variant,
    [switch] $TestDiagnostics,
    [switch] $Internal
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$localTools = Join-Path $PSScriptRoot 'local'
$scripts = Join-Path $localTools 'python/Scripts'
$python = Join-Path $scripts 'python.exe'
$cmake = Join-Path $scripts 'cmake.exe'
$ninja = Join-Path $scripts 'ninja.exe'
$setup = Join-Path $localTools 'msvc/setup_x86.bat'
$source = Join-Path $root $(if ($Variant -eq 'aao') {'Flame'} else {'reference/Flame-source'})
if ($Internal -and $Variant -ne 'aao') { throw '-Internal is an option of the variant aao' }
if ($Internal -and -not (Test-Path -PathType Leaf -LiteralPath (Join-Path $root 'src/internal/instrumentation.cmake'))) {
    throw 'This source has no development instrumentation (src\internal): only the build for players can be made'
}
$build = Join-Path $root "builds/work-$Variant$(if ($Internal) { '-internal' })"
$install = Join-Path $build 'install'
# Every path this script writes is checked by the project guard (tools/ProjectGuard.ps1).
. (Join-Path $PSScriptRoot 'ProjectGuard.ps1')
Assert-AaoNextPath $root, $source, $build, $install, (Join-Path $root 'logs')
foreach ($required in $python, $cmake, $ninja, $setup, (Join-Path $source 'CMakeLists.txt')) {
    if (-not (Test-Path -PathType Leaf -LiteralPath $required)) { throw "Required file missing: $required" }
}

$logName = "build-$Variant-$([DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ'))-$PID.log"
$logPath = Join-Path $root "logs/$logName"
Start-Transcript -LiteralPath $logPath | Out-Null
try {
    # Import the portable setup into this build process only.
    $buildEnv = & cmd.exe /d /c ('call "{0}" && set' -f $setup)
    if ($LASTEXITCODE) { throw "MSVC environment setup failed: $LASTEXITCODE" }
    foreach ($line in $buildEnv) {
        if ($line -match '^(PATH|INCLUDE|LIB|VCToolsVersion|WindowsSDKVersion|VSCMD_ARG_HOST_ARCH|VSCMD_ARG_TGT_ARCH)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    $env:PATH = "$scripts;$env:PATH"
    $env:PYTHONPATH = Join-Path $localTools 'python/Lib/site-packages'
    $env:GIT_CONFIG_COUNT = '2'
    $env:GIT_CONFIG_KEY_0 = 'safe.directory'
    $env:GIT_CONFIG_VALUE_0 = (Join-Path $root 'Flame').Replace('\','/')
    $env:GIT_CONFIG_KEY_1 = 'safe.directory'
    $env:GIT_CONFIG_VALUE_1 = (Join-Path $root 'reference/Flame-source').Replace('\','/')

    $venv = Join-Path $source '.venv'
    $buildPython = Join-Path $venv 'Scripts/python.exe'
    if (-not (Test-Path -LiteralPath $buildPython)) {
        & $python -m venv --without-pip $venv
        if ($LASTEXITCODE) { throw "Python environment creation failed: $LASTEXITCODE" }
    }
    & $buildPython -c 'import capstone; print("Capstone", capstone.__version__)'
    if ($LASTEXITCODE) { throw "Capstone is unavailable: $LASTEXITCODE" }
    Write-Output "MSVC $env:VCToolsVersion, Windows SDK $env:WindowsSDKVersion, target x86"
    & $python --version
    & $cmake --version
    & $ninja --version
    $options = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DNO_VCRUNTIME=ON',
        "-DCMAKE_INSTALL_PREFIX=$install", "-DPython3_EXECUTABLE=$buildPython")
    if ($Variant -eq 'aao') { $options += "-DAAO_INTERNAL_INSTRUMENTATION=$(if ($Internal) { 'ON' } else { 'OFF' })" }
    & $cmake -S $source -B $build @options
    if ($LASTEXITCODE) { throw "CMake configure failed: $LASTEXITCODE" }
    & $cmake --build $build --parallel 6
    if ($LASTEXITCODE) { throw "CMake build failed: $LASTEXITCODE" }
    if ($Variant -eq 'aao' -and $TestDiagnostics) {
        & $cmake --build $build --target aao_log_test
        if ($LASTEXITCODE) { throw "Diagnostics test driver build failed: $LASTEXITCODE" }
        # The equivalence test links the reconstruction object code that Flame.dll links.
        & $cmake --build $build --target aao_recon_test
        if ($LASTEXITCODE) { throw "Native AI equivalence test build failed: $LASTEXITCODE" }
    }
    & $cmake --install $build
    if ($LASTEXITCODE) { throw "CMake installation failed: $LASTEXITCODE" }
    if ($Variant -eq 'aao') {
        $version = (Get-Content -Raw -LiteralPath (Join-Path $root 'VERSION')).Trim()
        $commit = & git -C $source rev-parse HEAD
        if ($LASTEXITCODE) { throw "Cannot read Flame source revision: $LASTEXITCODE" }
        @(
            'project=DK2 Advanced AI Overhaul',
            'development_line=AAO Next (native foundation)',
            "version=$version",
            "flame_source=$commit",
            'flame_locally_modified=true',
            'game=GOG 1.7_alttab_hotfix English',
            'architecture=x86',
            'configuration=Release',
            'generator=Ninja',
            'no_vcruntime=ON',
            "msvc_toolset=$env:VCToolsVersion",
            "windows_sdk=$($env:WindowsSDKVersion.TrimEnd('\'))",
            "cmake=$(& $cmake --version | Select-Object -First 1)",
            "ninja=$(& $ninja --version)",
            "instrumentation=$(if ($Internal) { 'internal' } else { 'none' })"
        ) | Set-Content -Encoding ascii -LiteralPath (Join-Path $install 'BUILD_INFO.txt')

        # Source and build provenance beside the modules. The record identifies the AAO sources, the Flame
        # base revision with its local modifications and the modules actually compiled and installed. It reads the
        # Flame checkout only (rev-parse, status); it changes no repository.
        $sha = { param($path) (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash }
        $fingerprint = {
            param($entries)
            $text = (($entries | ForEach-Object { "$($_.sha256)  $($_.path)" }) -join "`n") + "`n"
            $hasher = [Security.Cryptography.SHA256]::Create()
            try { [BitConverter]::ToString($hasher.ComputeHash([Text.Encoding]::UTF8.GetBytes($text))).Replace('-', '') }
            finally { $hasher.Dispose() }
        }
        $aaoFiles = @(
            Get-ChildItem -LiteralPath (Join-Path $root 'src') -Recurse -File
            Get-ChildItem -LiteralPath (Join-Path $root 'tests') -File -Filter '*.cpp'
            Get-ChildItem -LiteralPath (Join-Path $root 'tests') -File -Filter '*.inc'
            # A development build's own rule tests.
            if ($Internal) { Get-ChildItem -LiteralPath (Join-Path $root 'tests/internal') -File }
            Get-Item -LiteralPath (Join-Path $root 'config/AAO_Behavior.native-equivalent.toml')
            Get-Item -LiteralPath (Join-Path $root 'VERSION')
            Get-Item -LiteralPath (Join-Path $root 'config/AAO_Behavior_Normal.toml')
            # The AAO - Easy profile's shipped configuration.
            Get-Item -LiteralPath (Join-Path $root 'config/AAO_Behavior_Easy.toml')
            # The AAO - Hard profile's shipped configuration.
            Get-Item -LiteralPath (Join-Path $root 'config/AAO_Behavior_Hard.toml')
            # The My Keeper profile's shipped configuration: the values of the native-equivalent file.
            Get-Item -LiteralPath (Join-Path $root 'config/AAO_Behavior_MyKeeper.toml')
        ) | Where-Object {
            # The build for players is not made of src\internal, and its record does not name it.
            $Internal -or $_.FullName.Substring($root.Length + 1) -notmatch '^src[\\/]internal[\\/]'
        } | Sort-Object FullName | ForEach-Object {
            [ordered]@{ path = $_.FullName.Substring($root.Length + 1).Replace('\', '/'); sha256 = & $sha $_.FullName }
        }
        $flameStatus = @(& git -C $source status --porcelain --untracked-files=all)
        if ($LASTEXITCODE) { throw "Cannot read Flame working tree status: $LASTEXITCODE" }
        $flameFiles = @($flameStatus | Where-Object { $_ } | ForEach-Object {
            $relative = $_.Substring(3).Trim('"')
            $path = Join-Path $source $relative
            [ordered]@{
                status = $_.Substring(0, 2).Trim()
                path = $relative
                sha256 = if (Test-Path -PathType Leaf -LiteralPath $path) { & $sha $path } else { $null }
            }
        })
        $modules = [ordered]@{}
        foreach ($file in 'PATCH.dll', 'flame/Flame.dll', 'flame/DKII.dll') {
            $compiled = & $sha (Join-Path $build "bin/$file")
            $installed = & $sha (Join-Path $install $file)
            if ($compiled -ne $installed) { throw "The installed module differs from the compiled one: $file" }
            $modules[$file] = $installed
        }
        $flameDll = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes((Join-Path $install 'flame/Flame.dll')))
        if ($flameDll.IndexOf($version, [StringComparison]::Ordinal) -lt 0) {
            throw "The compiled Flame.dll does not contain the AAO version $version"
        }
        # The Configuration & Launcher is part of every AAO build. It is compiled here from the same VERSION and schema
        # (src/behavior_config.h) and put into the install tree, from which tools\Prepare-Game.ps1 copies it into the
        # root of the installation.
        & (Join-Path $PSHOME 'pwsh.exe') -NoProfile -File (Join-Path $PSScriptRoot 'Build-ConfigManager.ps1') -BuildOnly
        if ($LASTEXITCODE) { throw "The Configuration & Launcher did not build (exit $LASTEXITCODE)" }
        $launcherBuilt = Join-Path $root 'builds/work-config-manager/Advanced_AI_Overhaul.exe'
        if (-not (Test-Path -PathType Leaf -LiteralPath $launcherBuilt)) { throw "Missing: $launcherBuilt" }
        if ((Get-Item -LiteralPath $launcherBuilt).VersionInfo.ProductVersion -cne $version) {
            throw "The launcher's version is not $version"
        }
        Copy-Item -LiteralPath $launcherBuilt -Destination (Join-Path $install 'Advanced_AI_Overhaul.exe') -Force
        # Its resource folder (config-manager\src\resources.h): art, the original icons and the language files.
        $launcherResources = Join-Path $root 'builds/work-config-manager/Launcher'
        if (-not (Test-Path -PathType Container -LiteralPath $launcherResources)) { throw "Missing: $launcherResources" }
        $installedResources = Join-Path $install 'Launcher'
        if (Test-Path -LiteralPath $installedResources) { Remove-Item -LiteralPath $installedResources -Recurse -Force }
        Copy-Item -LiteralPath $launcherResources -Destination $installedResources -Recurse -Force
        $resourceFiles = @(Get-ChildItem -LiteralPath $installedResources -File -Recurse |
            ForEach-Object { [IO.Path]::GetRelativePath($install, $_.FullName).Replace('\', '/') } | Sort-Object)
        # The original pictures it ships: the record Build-ConfigManager.ps1 wrote.
        $originalsRecord = Join-Path $root 'builds/work-config-manager/originals.txt'
        $originalPictures = 0
        if ((Test-Path -PathType Leaf -LiteralPath $originalsRecord) -and
            ((Get-Content -LiteralPath $originalsRecord -TotalCount 1) -match '^originals=(\d+)$')) {
            $originalPictures = [int] $Matches[1]
        }
        # The launcher's sources: what its program and its resource folder are made from, without its own tests and the
        # texts of its package. Recorded so that a later change of the launcher can be told, by content, from a change
        # of the supplied configuration alone.
        $launcherSources = @(
            Get-Item -LiteralPath (Join-Path $root 'config-manager/CMakeLists.txt')
            foreach ($folder in 'src', 'lang', 'art', 'texts') {
                Get-ChildItem -LiteralPath (Join-Path $root "config-manager/$folder") -Recurse -File
            }
        ) | Where-Object { $_.FullName -notmatch '\\__pycache__\\' } | Sort-Object FullName | ForEach-Object {
            [ordered]@{ path = $_.FullName.Substring($root.Length + 1).Replace('\', '/'); sha256 = & $sha $_.FullName }
        }
        $driver = Join-Path $build 'src/aao_log_test.exe'
        [ordered]@{
            project = 'DK2 Advanced AI Overhaul'
            development_line = 'AAO Next (native foundation)'
            version = $version
            instrumentation = $(if ($Internal) { 'internal' } else { 'none' })
            built_utc = [DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ')
            build_log = "logs/$logName"
            configuration = [ordered]@{
                build_type = 'Release'; architecture = 'x86'; generator = 'Ninja'; no_vcruntime = 'ON'
                msvc_toolset = $env:VCToolsVersion; windows_sdk = $env:WindowsSDKVersion.TrimEnd('\')
                cmake = "$(& $cmake --version | Select-Object -First 1)"; ninja = "$(& $ninja --version)"
            }
            flame = [ordered]@{
                base_revision = "$commit"
                locally_modified = [bool]$flameFiles.Count
                modified_files = $flameFiles
                modifications_fingerprint = if ($flameFiles.Count) { & $fingerprint $flameFiles } else { $null }
            }
            aao_sources = [ordered]@{
                fingerprint = & $fingerprint $aaoFiles
                files = $aaoFiles
            }
            modules = [ordered]@{
                compiled_matches_installed = $true
                version_string_in_flame_dll = $true
                sha256 = $modules
            }
            launcher = [ordered]@{
                file = 'Advanced_AI_Overhaul.exe'
                sha256 = & $sha (Join-Path $install 'Advanced_AI_Overhaul.exe')
                original_pictures = $originalPictures
                sources = [ordered]@{
                    fingerprint = & $fingerprint $launcherSources
                    files = $launcherSources
                }
                resources = [ordered]@{
                    folder = 'Launcher'
                    files = $resourceFiles
                    fingerprint = if ($resourceFiles.Count) {
                        & $fingerprint @($resourceFiles | ForEach-Object { [pscustomobject]@{ path = $_; sha256 = & $sha (Join-Path $install $_) } })
                    } else { $null }
                }
            }
            test_driver = if ($TestDiagnostics -and (Test-Path -PathType Leaf -LiteralPath $driver)) {
                [ordered]@{ path = "$((Split-Path -Leaf (Split-Path -Parent $build)))/$(Split-Path -Leaf $build)/src/aao_log_test.exe"; sha256 = & $sha $driver }
            } else { $null }
        } | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $install 'BUILD_PROVENANCE.json')
    }
    Write-Output $install
} finally {
    Stop-Transcript | Out-Null
}
