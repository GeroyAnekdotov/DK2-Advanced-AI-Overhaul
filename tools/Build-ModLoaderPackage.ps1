# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.

<#
.SYNOPSIS
Builds the package of AAO for the Flame Mod Loader and checks it. Publishes nothing and starts no game.
.DESCRIPTION
Every release of AAO has two packages made of one source: the standalone installation (tools\Build-Release.ps1) and
this one, AAO as the module "aao" of the Flame Mod Loader. tools\Build-Release.ps1 runs this script, so a release
without this package, or with one that fails a check, does not come about.

Needs PowerShell 7, Git, the portable MSVC in tools\local\msvc, CMake, Ninja and Python in tools\local\python, and
the developer kit of the loader named in mod-loader\loader.json. The kit is a download of the loader's own release:
it is expected in tools\local\flame-mod-loader\download and accepted only with the recorded SHA-256. A module fits
exactly one build of the loader.

Steps:
  1. The source is the one of the standalone build of this version: every file its BUILD_PROVENANCE.json names (AAO's
     sources, the changed files of Flame and its revision, the launcher's sources) is compared by SHA-256. A
     difference stops the run (-SkipSourceCheck: for work on the module only; Build-Release.ps1 never uses it).
  2. The developer kit is unpacked from the checked archive.
  3. builds\work-mod-loader\stage gets what the module takes of AAO's version of Flame (mod-loader\MODULE_SOURCES.psd1).
     AAO's own sources are compiled where they are.
  4. aao.dll and the equivalence test with the module's own object code are built (x86, Release), and the exports of
     aao.dll are checked: every claimed function has to be code of the module (tests\check_mod_loader_package.py --module).
  5. The equivalence test: the reconstructed functions as the module runs them against the original machine code.
     -ReuseEquivalence takes the result of an earlier run of this script when the test program is the same file.
  6. The package: the module, the supplied configurations, and as the configurator the launcher and the
     configuration checker of the standalone build, file for file. The icons cut from the DK2 World Editor stay out.
  7. tests\check_mod_loader_package.py on the finished archive.

Writes, inside this project only:
  builds\work-mod-loader\                                        the kit, the stage and the build
  builds\release\AAO-<version>-FlameModLoader-<loader>\          the package's tree, made again on every run
  builds\release\AAO-<version>-FlameModLoader-<loader>.zip       the package
  logs\test-runs\module-<version>-<UTC>\                         results.json and the output of the checks
A package that fails is not left in builds\release. Exit code 0: built and every check passed; 1: otherwise.
#>
[CmdletBinding()]
param(
    [string] $Version,
    # Only the module and its equivalence test program are compiled.
    [switch] $BuildOnly,
    # The module and its equivalence test, but no package.
    [switch] $NoPackage,
    [switch] $SkipSourceCheck,
    [switch] $ReuseEquivalence
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'ProjectGuard.ps1')
$sourceVersion = (Get-Content -Raw -LiteralPath (Join-Path $root 'VERSION')).Trim()
if (-not $Version) { $Version = $sourceVersion }
if ($Version -cne $sourceVersion) { throw "The source is of version $sourceVersion, not ${Version}: a module can only be built of the present source." }
$loader = Get-Content -Raw -LiteralPath (Join-Path $root 'mod-loader/loader.json') | ConvertFrom-Json
$name = "AAO-$Version-FlameModLoader-$($loader.version)"
$project = Join-Path $root 'mod-loader'
$work = Join-Path $root 'builds\work-mod-loader'
$stage = Join-Path $work 'stage'
$build = Join-Path $work 'build'
$kitFolder = Join-Path $work "kit-$($loader.version)"
$standalone = Join-Path $root "builds\DK2_Advanced_AI_Overhaul_$Version"
$tree = Join-Path $root "builds\release\$name"
$archive = "$tree.zip"
$stamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ')
$record = Join-Path $root "logs\test-runs\module-$Version-$stamp"
Assert-AaoNextPath $root, $work, $stage, $build, $kitFolder, $tree, $archive, $record
$python = Join-Path $PSScriptRoot 'local\python\Scripts\python.exe'
$cmake = Join-Path $PSScriptRoot 'local\python\Scripts\cmake.exe'
$setup = Join-Path $PSScriptRoot 'local\msvc\setup_x86.bat'
$flame = Join-Path $root 'Flame'
$utf8 = [Text.UTF8Encoding]::new($false)
foreach ($required in $python, $cmake, $setup) {
    if (-not (Test-Path -PathType Leaf -LiteralPath $required)) { throw "Required file missing: $required" }
}

function Get-Sha([string] $Path) { (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash }
function Invoke-Tool([string] $What, [scriptblock] $Command) {
    & $Command
    if ($LASTEXITCODE) { throw "$What failed with exit code $LASTEXITCODE" }
}
# Written only when it differs, so that nothing is compiled again without a reason.
function Set-Generated([string] $Path, [string] $Content) {
    [IO.Directory]::CreateDirectory((Split-Path -Parent $Path)) | Out-Null
    if (-not (Test-Path -LiteralPath $Path) -or [IO.File]::ReadAllText($Path) -cne $Content) { [IO.File]::WriteAllText($Path, $Content, $utf8) }
}

$checks = [Collections.Generic.List[object]]::new()
function Add-Check([string] $CheckName, [string] $Status, [string] $Detail) {
    $checks.Add([ordered]@{ name = $CheckName; status = $Status; detail = $Detail })
    Write-Host ('{0,-8} {1}  {2}' -f $Status.ToUpperInvariant(), $CheckName, $Detail)
}

# A package of an earlier run never stands for this one.
foreach ($old in $tree, $archive) { if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force } }
[IO.Directory]::CreateDirectory($record) | Out-Null
$failure = $null
$dll = Join-Path $build 'aao.dll'
$test = Join-Path $build 'aao_recon_test.exe'
$built = $false
try {
    # 1. One source for both packages.
    $revision = (& git -c "safe.directory=$($flame.Replace('\', '/'))" -C $flame rev-parse HEAD)
    if ($LASTEXITCODE) { throw 'Cannot read the Flame revision' }
    if ($SkipSourceCheck) {
        Add-Check 'one source for both packages' 'skipped' '-SkipSourceCheck: this package is not for a release'
    } else {
        $provenanceFile = Join-Path $standalone 'BUILD_PROVENANCE.json'
        if (-not (Test-Path -PathType Leaf -LiteralPath $provenanceFile)) { throw "There is no standalone build of ${Version}: $provenanceFile" }
        $provenance = Get-Content -Raw -LiteralPath $provenanceFile | ConvertFrom-Json
        if ($provenance.version -cne $Version) { throw "$provenanceFile is of version $($provenance.version)" }
        if ($provenance.flame.base_revision -cne $revision) { throw "The standalone build is of Flame $($provenance.flame.base_revision), the checkout is $revision" }
        $compared = 0
        $differing = @(
            foreach ($group in @($provenance.aao_sources.files, $root), @($provenance.launcher.sources.files, $root), @($provenance.flame.modified_files, $flame)) {
                foreach ($file in $group[0]) {
                    $compared++
                    $path = Join-Path $group[1] $file.path
                    if (-not (Test-Path -PathType Leaf -LiteralPath $path) -or (Get-Sha $path) -ne $file.sha256) { $file.path }
                }
            }
            # A source the standalone build did not know.
            $known = @($provenance.aao_sources.files.path)
            Get-ChildItem -LiteralPath (Join-Path $root 'src') -Recurse -File | ForEach-Object {
                $relative = [IO.Path]::GetRelativePath($root, $_.FullName).Replace('\', '/')
                # src\internal is the instrumentation of a development build: no package for players is made of it.
                if ($relative -like 'src/internal/*') { return }
                if ($relative -notin $known) { "$relative (new)" }
            }
        )
        if ($differing.Count) { throw "The source is not the one of the standalone build $Version. Different: $($differing -join ', '). Build and prepare the standalone build again first." }
        Add-Check 'one source for both packages' 'passed' "$compared files as in the standalone build, Flame $($revision.Substring(0, 7))"
    }

    # 2. The developer kit.
    $kitArchive = Join-Path $PSScriptRoot "local\flame-mod-loader\download\$($loader.developer_kit)"
    if (-not (Test-Path -PathType Leaf -LiteralPath $kitArchive)) { throw "The developer kit of the Flame Mod Loader $($loader.version) is missing. Download $($loader.url) to $kitArchive" }
    if ((Get-Sha $kitArchive) -ne $loader.developer_kit_sha256) { throw "$kitArchive is not the developer kit mod-loader\loader.json names (SHA-256)" }
    if (Test-Path -LiteralPath $kitFolder) { Remove-Item -LiteralPath $kitFolder -Recurse -Force }
    Expand-Archive -LiteralPath $kitArchive -DestinationPath $kitFolder
    $sdk = @(Get-ChildItem -LiteralPath $kitFolder -Recurse -File -Filter 'flame_module_sdk.cmake')
    if ($sdk.Count -ne 1) { throw 'The developer kit has no sdk\flame_module_sdk.cmake' }
    $sdk = $sdk[0].FullName
    $about = Get-Content -Raw -LiteralPath $sdk
    if ([regex]::Match($about, 'Flame Mod Loader (\S+)').Groups[1].Value -cne $loader.version) { throw "The developer kit is not of version $($loader.version)" }
    Add-Check 'developer kit of the loader' 'passed' "$($loader.version), SHA-256 as recorded"

    # 3. What the module takes of AAO's version of Flame.
    $manifest = Import-PowerShellDataFile -LiteralPath (Join-Path $project 'MODULE_SOURCES.psd1')
    foreach ($file in $manifest.FlameFiles) {
        Set-Generated (Join-Path $stage "flame\src\$file") ([IO.File]::ReadAllText((Join-Path $flame "src\$file")))
    }
    $text = @("// Made by tools\Build-ModLoaderPackage.ps1: functions of AAO, cut out of its versions of Flame's files.") +
        @($manifest.Includes | ForEach-Object { "#include <$_>" }) + ''
    foreach ($function in $manifest.Cut) {
        $lines = [IO.File]::ReadAllLines((Join-Path $flame "src\$($function.File)"))
        $first = [Array]::IndexOf($lines, $function.First)
        if ($first -lt 0) { throw "The function '$($function.First)' is not in Flame\src\$($function.File)" }
        $last = [Array]::IndexOf($lines, '}', $first)
        if ($last -lt 0) { throw "The end of '$($function.First)' was not found" }
        $text += @("// from $($function.File)") + $lines[$first..$last] + ''
    }
    Set-Generated (Join-Path $stage 'generated\aao_replaced_functions.cpp') (($text -join "`n") + "`n")
    Set-Generated (Join-Path $stage 'generated\aao_version.h') ([IO.File]::ReadAllText((Join-Path $root 'src\aao_version.h.in')).
        Replace('@AAO_VERSION@', $Version).Replace('@GIT_SHA1@', $revision))

    # 4. The build.
    $variables = & cmd.exe /d /c ('call "{0}" && set' -f $setup)
    if ($LASTEXITCODE) { throw "MSVC environment setup failed: $LASTEXITCODE" }
    foreach ($line in $variables) {
        if ($line -match '^(PATH|INCLUDE|LIB|LIBPATH|VCToolsVersion|WindowsSDKVersion|VSCMD_ARG_HOST_ARCH|VSCMD_ARG_TGT_ARCH)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    $env:PATH = "$(Split-Path -Parent $python);$env:PATH"
    $buildLog = Join-Path $record 'build.log'
    Invoke-Tool "CMake configure (see $buildLog)" {
        & $cmake -S $project -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DFLAME_MODULE_SDK=$($sdk.Replace('\', '/'))" `
            "-DAAO_STAGE=$($stage.Replace('\', '/'))" *>> $buildLog }
    Invoke-Tool "The build of the module (see $buildLog)" { & $cmake --build $build --parallel 6 --target aao aao_recon_test *>> $buildLog }
    $built = $true
    $warnings = @(Select-String -LiteralPath $buildLog -Pattern ': warning ').Count
    Add-Check 'the module builds' 'passed' "aao.dll, $((Get-Item -LiteralPath $dll).Length) bytes, SHA-256 $(Get-Sha $dll), $warnings warnings"
    # A claimed function without code of the module behind it hangs the game at its first call; also with -BuildOnly.
    $output = @(& $python -I -B (Join-Path $root 'tests\check_mod_loader_package.py') --module $dll 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $output | Set-Content -Encoding utf8 -LiteralPath (Join-Path $record 'module-check.log')
    if ($code) { throw "The module failed its checks: $(@($output | Where-Object { $_ -notmatch '^ok ' } | ForEach-Object Trim) -join ' ')" }
    Add-Check 'the exports of the module' 'passed' "$($output | Select-Object -Last 1)"

    if (-not $BuildOnly) {
        # 5. The equivalence test on the module's object code.
        $reused = $null
        if ($ReuseEquivalence) {
            $reused = Get-ChildItem -Path (Join-Path $root 'logs\test-runs\module-*\results.json') -ErrorAction Ignore |
                Sort-Object LastWriteTimeUtc -Descending | Where-Object {
                    $earlier = Get-Content -Raw -LiteralPath $_.FullName | ConvertFrom-Json
                    $earlier.equivalence_test_sha256 -eq (Get-Sha $test) -and
                        @($earlier.checks | Where-Object { $_.name -eq 'equivalence of the module' -and $_.status -eq 'passed' }).Count
                } | Select-Object -First 1
        }
        if ($reused) {
            Add-Check 'equivalence of the module' 'reused' "the same test program passed in $(Split-Path -Leaf $reused.DirectoryName)"
        } else {
            $output = @(& $test (Join-Path $root 'reference\Original-GOG-1.7\DKII-DX.exe') (Join-Path $flame 'mapping\DKII_EXE_v170.refmap') `
                --report (Join-Path $record 'native-ai-equivalence.json') 2>&1 | ForEach-Object { "$_" })
            $code = $LASTEXITCODE
            $output | Set-Content -Encoding utf8 -LiteralPath (Join-Path $record 'native-ai-equivalence.log')
            $numbers = foreach ($key in 'cases', 'differences') {
                $found = $output | Select-String -Pattern "^\s*`"$key`": (\d+)" | Select-Object -First 1
                if ($found) { [long] $found.Matches[0].Groups[1].Value } else { -1 }
            }
            if ($code -or $numbers[0] -le 0 -or $numbers[1] -ne 0 -or -not ($output -match '^native AI equivalence: passed$')) {
                throw "The equivalence test of the module failed (exit code $code, $($numbers[1]) differences): $record\native-ai-equivalence.log"
            }
            Add-Check 'equivalence of the module' 'passed' "$($numbers[0]) cases, 0 differences"
        }
    }

    if (-not $BuildOnly -and -not $NoPackage) {

        # 6. The package.
        $imgui = [IO.File]::ReadAllText((Join-Path $flame 'libs\imgui-1.92.3\LICENSE.txt')).Trim()
        $lodepng = [IO.File]::ReadAllText((Join-Path $flame 'libs\lodepng-20221108\LICENSE')).Trim()
        foreach ($folder in 'modules', 'game\AAO', 'configurator\Launcher\art', 'configurator\Launcher\lang') { [IO.Directory]::CreateDirectory((Join-Path $tree $folder)) | Out-Null }
        foreach ($file in 'mod.json', 'README.txt', 'THIRD_PARTY_NOTICES.txt') {
            $t = [IO.File]::ReadAllText((Join-Path $project "package\$file")).Replace('@AAO_VERSION@', $Version).
                Replace('@LOADER_VERSION@', $loader.version).Replace('@IMGUI_LICENSE@', $imgui).Replace('@LODEPNG_LICENSE@', $lodepng)
            if ($t -match '@[A-Z_]+@') { throw "$file keeps a placeholder: $($Matches[0])" }
            [IO.File]::WriteAllText((Join-Path $tree $file), ($t -replace "`r?`n", "`r`n"), $utf8)
        }
        Copy-Item -LiteralPath $dll -Destination (Join-Path $tree 'modules')
        foreach ($file in 'AAO_Behavior_Normal.default.toml', 'AAO_Behavior_Easy.default.toml', 'AAO_Behavior_Hard.default.toml', 'AAO_Behavior_MyKeeper.default.toml', 'AAO_Behavior.native-equivalent.toml') {
            Copy-Item -LiteralPath (Join-Path $standalone $file) -Destination (Join-Path $tree 'game\AAO')
        }
        foreach ($file in 'Advanced_AI_Overhaul.exe', 'aao_config_check.exe') { Copy-Item -LiteralPath (Join-Path $standalone $file) -Destination (Join-Path $tree 'configurator') }
        foreach ($folder in 'art', 'lang') { Copy-Item -Path (Join-Path $standalone "Launcher\$folder\*") -Destination (Join-Path $tree "configurator\Launcher\$folder") }

        # 7. The archive is packed and checked by the same program: the same content gives the same archive.
        $output = @(& $python -I -B (Join-Path $root 'tests\check_mod_loader_package.py') --tree $tree --package $archive --standalone $standalone `
            --project $root --work (Join-Path $work 'package-check') 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
        $output | Set-Content -Encoding utf8 -LiteralPath (Join-Path $record 'package-check.log')
        $output | Where-Object { $_ -notmatch '^ok ' } | Write-Host
        if ($code) { throw "The package failed its checks: $record\package-check.log" }
        Add-Check 'the finished package' 'passed' "$($output | Select-Object -Last 1)"
    }
} catch {
    $failure = $_.Exception.Message
    Add-Check 'run' 'failed' $failure
    foreach ($bad in $tree, $archive) { if (Test-Path -LiteralPath $bad) { Remove-Item -LiteralPath $bad -Recurse -Force } }
}

$finished = Test-Path -PathType Leaf -LiteralPath $archive
[ordered]@{
    tool = 'AAO package for the Flame Mod Loader'
    version = $Version
    loader = $loader.version
    started_utc = $stamp
    release_ready = ($finished -and -not $failure -and -not $SkipSourceCheck)
    archive = if ($finished) { Split-Path -Leaf $archive } else { $null }
    archive_sha256 = if ($finished) { Get-Sha $archive } else { $null }
    module_sha256 = if ($built) { Get-Sha $dll } else { $null }
    equivalence_test_sha256 = if ($built) { Get-Sha $test } else { $null }
    checks = $checks
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $record 'results.json') -Encoding utf8
Write-Output "AAO_MODULE_RECORD=$record"
if ($failure) { Write-Output "The package for the Flame Mod Loader was not made: $failure"; exit 1 }
if ($finished) { Write-Output "Package: $archive" }
exit 0
