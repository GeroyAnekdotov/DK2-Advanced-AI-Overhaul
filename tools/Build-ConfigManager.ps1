# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.

<#
.SYNOPSIS
Builds the AAO Configuration & Launcher (Advanced_AI_Overhaul.exe), runs its checks and, with -Package, prepares
the folder for release.
.DESCRIPTION
Requires PowerShell 7, the portable VS 2022 and SDK in tools\local\msvc, CMake and Ninja in tools\local\python, and
Dear ImGui and LodePNG in Flame\libs. The source is config-manager; the gameplay module (Flame) is not built and
nothing of it changes.

Steps:
  1. config-manager\texts\generate_ui_texts.py --check: the English texts built into the program (src\ui_texts.inc)
     are those of the language file config-manager\lang\en.json; then configure and build config-manager into
     builds\work-config-manager (Release, x86, static runtime), with the resource folder Launcher beside the program
     (art, the original icons, the language files; config-manager\src\resources.h);
  2. tests\test_config_manager.ps1: the model tests, the application's self-checks and save path on a sandbox copy,
     a picture of every page and the interaction test (see that script for the checks and their write scope);
  3. with -Package, only when every check passed:
     builds\config-manager\AAO_ConfigManager_<version>   Advanced_AI_Overhaul.exe, its resource folder Launcher (art,
                                                         icons, lang), README.txt, THIRD_PARTY_NOTICES.txt and
                                                         SHA256SUMS.txt; replaced on every run
     The program is also in every playable build's root (tools\Build-Flame.ps1).
The version is the project's VERSION: the configuration schema the manager edits.

Nothing is written outside this project, and no playable build, launcher or active configuration of the user is
changed. A transcript goes to logs\build-config-manager-<UTC>.log.
Exit code 0: built and every check passed; 1: the build or a check failed.
#>
[CmdletBinding()]
param(
    [switch] $Package,
    # Compile only, without the checks and the package. tools\Build-Flame.ps1 calls it so that every AAO build carries
    # the launcher of its own version and schema; the checks run on the prepared build afterwards.
    [switch] $BuildOnly,
    # The sources of the original pictures the program embeds (config-manager\src\local_art.h): the DK2 World Editor's
    # Graphics folder and the folder of the neutral creatures' level marker. They are local files of the developer,
    # never files of the source tree. Without them the program is built without the originals and shows AAO's own
    # pictures; tools\Build-Release.ps1 refuses such a program.
    [string] $EditorGraphics = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'DK2_Original\DK2 Editor\Graphics'),
    [string] $MarkerFolder = (Join-Path $PSScriptRoot 'local\art'),
    # The game build the checks read the configuration and its checker from. Default: the newest valid playable build
    # for players (tools\Find-LatestPlayableBuild.ps1, which never takes a build for internal testing). Name a build
    # here to check against another one, such as a build for internal testing.
    [string] $GameBuild
)
if ($Package -and $BuildOnly) { throw '-BuildOnly builds without the checks; -Package needs them.' }

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$localTools = Join-Path $PSScriptRoot 'local'
$scripts = Join-Path $localTools 'python/Scripts'
$cmake = Join-Path $scripts 'cmake.exe'
$ninja = Join-Path $scripts 'ninja.exe'
$setup = Join-Path $localTools 'msvc/setup_x86.bat'
$source = Join-Path $root 'config-manager'
$work = Join-Path $root 'builds/work-config-manager'
$distribution = Join-Path $root 'builds/config-manager'
. (Join-Path $PSScriptRoot 'ProjectGuard.ps1')
Assert-AaoNextPath $root, $work, $distribution, (Join-Path $root 'logs')
foreach ($required in $cmake, $ninja, $setup, (Join-Path $source 'CMakeLists.txt')) {
    if (-not (Test-Path -PathType Leaf -LiteralPath $required)) { throw "Required file missing: $required" }
}
$version = (Get-Content -LiteralPath (Join-Path $root 'VERSION') -Raw).Trim()
# AAO's own pictures the launcher reads from its resource folder (config-manager\src\resources.cpp names the same):
# its branding only. The pictures of the game's items are the originals of the icons folder, or the item's name.
$launcherArt = 'aao_app_256.png', 'aao_app_64.png', 'aao_launch_64.png', 'aao_easy_64.png', 'aao_hard_64.png', 'aao_mykeeper_64.png'
foreach ($name in $launcherArt) {
    if (-not (Test-Path -PathType Leaf -LiteralPath (Join-Path $source "art/$name"))) { throw "Picture missing: config-manager\art\$name" }
}

$logPath = Join-Path $root "logs/build-config-manager-$([DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ'))-$PID.log"
Start-Transcript -LiteralPath $logPath | Out-Null
$exitCode = 1
try {
    # The portable toolchain, for this process only.
    $buildEnv = & cmd.exe /d /c ('call "{0}" && set' -f $setup)
    if ($LASTEXITCODE) { throw "MSVC environment setup failed: $LASTEXITCODE" }
    foreach ($line in $buildEnv) {
        if ($line -match '^(PATH|INCLUDE|LIB|LIBPATH|VCToolsVersion|WindowsSDKVersion)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    $env:PATH = "$scripts;$env:PATH"
    Write-Output "AAO Configuration & Launcher $version; MSVC $env:VCToolsVersion, Windows SDK $env:WindowsSDKVersion, x86"

    # The texts the program is built with must be those of the text files: the generator only compares here.
    & (Join-Path $scripts 'python.exe') -I (Join-Path $source 'texts/generate_ui_texts.py') --check
    if ($LASTEXITCODE) { throw "config-manager\src\ui_texts.inc does not match the text files (exit $LASTEXITCODE): run config-manager\texts\generate_ui_texts.py" }

    & $cmake -S $source -B $work -G Ninja -DCMAKE_BUILD_TYPE=Release -DAAOCM_BUILD_APP=ON
    if ($LASTEXITCODE) { throw "CMake configure failed: $LASTEXITCODE" }

    # The launcher's resource folder (config-manager\src\resources.h), builds\work-config-manager\Launcher, made again
    # on every run: art (AAO's own pictures, config-manager\art), icons (the approved originals: the model's test
    # program cuts the sixteen cells of the editor's sheets and copies the marker) and lang (config-manager\lang).
    # originals.txt records the originals and their hashes; tools\Build-Flame.ps1 reads it.
    $resources = Join-Path $work 'Launcher'
    $originalsRecord = Join-Path $work 'originals.txt'
    Assert-AaoNextPath $resources
    if (Test-Path -LiteralPath $resources) { Remove-Item -LiteralPath $resources -Recurse -Force }
    foreach ($folder in 'art', 'icons', 'lang') { [IO.Directory]::CreateDirectory((Join-Path $resources $folder)) | Out-Null }
    foreach ($name in $launcherArt) {
        Copy-Item -LiteralPath (Join-Path $source "art/$name") -Destination (Join-Path $resources 'art') -Force
    }
    foreach ($file in Get-ChildItem -LiteralPath (Join-Path $source 'lang') -File | Where-Object {
            ($_.Extension -eq '.json' -and -not $_.Name.StartsWith('new_keys')) -or $_.Name -eq 'TRANSLATING.txt' }) {
        Copy-Item -LiteralPath $file.FullName -Destination (Join-Path $resources 'lang') -Force
    }
    & $cmake --build $work --parallel 6 --target aaocm_tests
    if ($LASTEXITCODE) { throw "CMake build of the model tests failed: $LASTEXITCODE" }
    $haveSources = (Test-Path -PathType Leaf -LiteralPath (Join-Path $EditorGraphics 'KeeperSpellIcons.bmp')) -and
        (Test-Path -PathType Leaf -LiteralPath (Join-Path $MarkerFolder 'AAO_Neutral_Creature.png'))
    $icons = @()
    if ($haveSources) {
        $made = & (Join-Path $work 'aaocm_tests.exe') --original-sources (Join-Path $resources 'icons') $MarkerFolder $EditorGraphics
        if ($LASTEXITCODE) { throw "The sources of the original pictures could not be made: $($made -join '; ')" }
        $icons = @(Get-ChildItem -LiteralPath (Join-Path $resources 'icons') -File -Filter '*.png' | Sort-Object Name)
    }
    $record = @("originals=$($icons.Count)")
    foreach ($file in $icons) { $record += "$((Get-FileHash -Algorithm SHA256 -LiteralPath $file.FullName).Hash)  $($file.Name)" }
    [IO.File]::WriteAllText($originalsRecord, ($record -join "`r`n") + "`r`n", [Text.UTF8Encoding]::new($false))
    if ($icons.Count) {
        Write-Output "Original pictures: $($icons.Count) in Launcher\icons (the DK2 World Editor's icon cells and the level marker)"
    } else {
        Write-Output "WARNING: no original pictures (no DK2 World Editor at $EditorGraphics, or no marker in $MarkerFolder)"
    }
    & $cmake --build $work --parallel 6
    if ($LASTEXITCODE) { throw "CMake build failed: $LASTEXITCODE" }

    if (-not $BuildOnly) {
        $checkArguments = @('-NoProfile', '-File', (Join-Path $root 'tests/test_config_manager.ps1'))
        if ($GameBuild) { $checkArguments += '-GameBuild', (Resolve-Path -LiteralPath $GameBuild).Path }
        & (Join-Path $PSHOME 'pwsh.exe') @checkArguments
        if ($LASTEXITCODE) { throw "The checks failed (exit $LASTEXITCODE); nothing is packaged" }
    }

    if ($Package) {
        $folder = Join-Path $distribution "AAO_ConfigManager_$version"
        Assert-AaoNextPath $folder
        if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
        [IO.Directory]::CreateDirectory($folder) | Out-Null
        Copy-Item -LiteralPath (Join-Path $work 'Advanced_AI_Overhaul.exe') -Destination $folder -Force
        Copy-Item -LiteralPath $resources -Destination $folder -Recurse -Force
        Copy-Item -LiteralPath (Join-Path $source 'package/README.txt') -Destination $folder -Force
        $imgui = Join-Path $root 'Flame/libs/imgui-1.92.3/LICENSE.txt'
        $lodepng = Join-Path $root 'Flame/libs/lodepng-20221108/LICENSE'
        # The notices of the whole release (the launcher, Flame and the components built into them):
        # tools\release\THIRD_PARTY_NOTICES.template.txt with the licence texts of the libraries in Flame's tree.
        $template = Get-Content -Raw -LiteralPath (Join-Path $root 'tools/release/THIRD_PARTY_NOTICES.template.txt')
        $notices = $template.Replace('@AAO_VERSION@', $version).
            Replace('@IMGUI_LICENSE@', (Get-Content -LiteralPath $imgui -Raw).TrimEnd()).
            Replace('@LODEPNG_LICENSE@', (Get-Content -LiteralPath $lodepng -Raw).TrimEnd()).
            Replace('@CECILL_C_LICENSE@', (Get-Content -LiteralPath (Join-Path $root 'tools/release/licences/CeCILL-C_V1-en.txt') -Raw).Trim())
        $notices = ($notices.TrimEnd() -replace "`r?`n", "`r`n")
        [IO.File]::WriteAllText((Join-Path $folder 'THIRD_PARTY_NOTICES.txt'), $notices + "`r`n", [Text.UTF8Encoding]::new($false))
        $sums = Get-ChildItem -LiteralPath $folder -File -Recurse | Where-Object Name -ne 'SHA256SUMS.txt' |
            ForEach-Object { [IO.Path]::GetRelativePath($folder, $_.FullName) } | Sort-Object |
            ForEach-Object { '{0}  {1}' -f (Get-FileHash -LiteralPath (Join-Path $folder $_)).Hash.ToLowerInvariant(), $_ }
        [IO.File]::WriteAllText((Join-Path $folder 'SHA256SUMS.txt'), ($sums -join "`r`n") + "`r`n", [Text.UTF8Encoding]::new($false))

        # The program is also in the root of every playable build (tools\Build-Flame.ps1), where it is tried on the
        # build's own files.
        Write-Output "Packaged: $folder"
    }
    $exitCode = 0
} catch {
    Write-Output "Build-ConfigManager: $($_.Exception.Message)"
} finally {
    Stop-Transcript | Out-Null
}
exit $exitCode
