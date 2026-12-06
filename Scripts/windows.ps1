# Windows counterpart of Scripts/check.sh and Scripts/package_mac.sh (PLAN 12.3).
#   .\Scripts\windows.ps1 check              build without warnings, automation tests, Python selftests
#   .\Scripts\windows.ps1 check -Tests Wattlands.Hud
#   .\Scripts\windows.ps1 package            build, cook, stage; puts Dist\Windows and its zip there
# Engine: $env:UE_ROOT, else the default install folder. Reports: Saved\Check\ (deleted at start; Windows
# PowerShell writes them as UTF-16LE, not like the UTF-8 logs of the Mac scripts).
param(
    [ValidateSet("check", "package")]
    [string]$Task = "check",
    [string]$Tests = "Wattlands",
    [switch]$NoBuild
)

# Native tools write to stderr on purpose; "Stop" would turn that into a terminating error (PS 5.1),
# so every step is judged by its exit code instead.
$ErrorActionPreference = "Continue"
$ROOT = Split-Path -Parent $PSScriptRoot
$PROJECT = Join-Path $ROOT "Wattlands.uproject"
$OUT = Join-Path $ROOT "Saved\Check"
$UE = if ($env:UE_ROOT) { $env:UE_ROOT } else { "C:\Program Files\Epic Games\UE_5.8" }
$BATCH = Join-Path $UE "Engine\Build\BatchFiles"
$EDITOR_CMD = Join-Path $UE "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$PY = $null
$PyPrefix = @()
foreach ($candidate in @(@("py", "-3"), @("python", ""))) {
    if (Get-Command $candidate[0] -ErrorAction SilentlyContinue) {
        $PY = $candidate[0]
        if ($candidate[1]) { $PyPrefix = @($candidate[1]) }
        break
    }
}

$Failed = New-Object System.Collections.ArrayList
function Step($text) { Write-Host ("== " + $text) -ForegroundColor White }
function Fail($text) { Write-Host ("ERROR: " + $text) -ForegroundColor Red; [void]$Failed.Add($text) }

New-Item -ItemType Directory -Force -Path $OUT | Out-Null
# Old reports must not fake success when a run does not start at all
Get-ChildItem $OUT -Filter *.log -ErrorAction SilentlyContinue | Remove-Item

function Build {
    Step "C++ build"
    if ($NoBuild) { Write-Host "   skipped (-NoBuild)"; return }
    & (Join-Path $BATCH "Build.bat") WattlandsEditor Win64 Development -project="$PROJECT" -WaitMutex *> (Join-Path $OUT "build.log")
    if ($LASTEXITCODE -ne 0) { Fail "build failed (see Saved\Check\build.log)"; return }
    # MSVC and UBT write "warning C4996:", "error LNK4098:", clang writes "warning:"; case sensitive
    # like the grep in check.sh, so "Warning:" in engine text does not turn the build red. The spaces
    # before the colon let "cl : Command line warning D9002 : ..." count as well.
    $warnings = Select-String -Path (Join-Path $OUT "build.log") -Pattern "(warning|error)( [A-Z]+[0-9]+)? *:" -CaseSensitive |
        Where-Object { $_.Line -notmatch "SDK" }
    if ($warnings) { Fail "build has warnings (see Saved\Check\build.log)" }
}

# The selftests of check.sh that also run on Windows. Server/ and demo_online.py are left out: the relay
# imports the Unix-only "resource" module, and neither is needed to build or package the game.
$PyTests = @(
    @("Scripts/rider_lods_check.py", "Rider LODs"),
    @("Scripts/bike_contacts.py --selftest", "Bike fit"),
    @("Scripts/bike_lods_check.py", "Bike LODs"),
    @("Scripts/people_lods_check.py", "People LODs"),
    @("Scripts/trainer_bridge.py --selftest", "Trainer bridge"),
    @("Scripts/ant_bridge.py --selftest", "ANT+ bridge"),
    @("Scripts/strava_auth.py --selftest", "Strava login"),
    @("Scripts/tp_today_zwo.py --selftest", "TrainingPeaks conversion"),
    @("Scripts/make_workouts.py --selftest", "Workout catalog"),
    @("Scripts/make_rider_textures.py --selftest", "Rider textures"),
    @("Scripts/make_bike_textures.py --selftest", "Bike textures"),
    @("Scripts/make_space_textures.py --selftest", "Space textures"),
    @("Scripts/gpx_route.py --selftest", "Stelvio track"),
    @("Scripts/gpx_loop.py --selftest", "Sella Ronda track"),
    @("Scripts/merge_gltf_parts.py --selftest", "Merged kit models"),
    @("Scripts/make_sella_models.py --selftest", "Sella houses"),
    @("Scripts/make_village_models.py --selftest", "Village houses"),
    @("Scripts/terrace.py --selftest", "Sella terraces"),
    @("Scripts/check_translations.py", "UI translations")
)

function Python {
    # check.sh treats Python as mandatory; without it syntax, selftests and the FIT check would silently
    # not run, so a green run would mean nothing
    if (-not $PY) { Fail "no Python found (py -3 or python in PATH)"; return }
    Step "Python (syntax and selftests)"
    # The scripts write UTF-8 (their reconfigure guards); PowerShell 5.1 would decode that in the OEM code
    # page and garble umlauts in Saved\Check\python.log
    [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
    $syntax = Join-Path $OUT "syntax.log"
    # Single quotes only: PowerShell 5.1 hands one command line to a native exe and the C runtime of
    # python.exe throws embedded double quotes away, so open(f, "rb") would arrive as open(f, rb)
    $code = @'
import sys
bad = 0
for f in sys.argv[1:]:
    try:
        compile(open(f, 'rb').read(), f, 'exec')
    except SyntaxError as e:
        print('%s:%s: %s' % (f, e.lineno, e.msg)); bad += 1
sys.exit(bad > 0)
'@
    # The engine's Python is the oldest interpreter the pipeline has to accept (as PY_OLDEST in check.sh)
    $oldest = Join-Path $UE "Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
    $syntaxPy = if (Test-Path $oldest) { $oldest } else { $PY }
    $syntaxPrefix = if (Test-Path $oldest) { @() } else { $PyPrefix }
    $files = @((Get-ChildItem (Join-Path $ROOT "Scripts") -Filter *.py).FullName)   # @() keeps it an array
    $server = Join-Path $ROOT "Server"
    if (Test-Path $server) { $files += @((Get-ChildItem $server -Filter *.py).FullName) }
    & $syntaxPy $syntaxPrefix -I -c $code @files *> $syntax
    if ($LASTEXITCODE -ne 0) { Fail "Python syntax (see Saved\Check\syntax.log)" }

    $log = Join-Path $OUT "python.log"
    if (Test-Path $log) { Remove-Item $log }
    foreach ($test in $PyTests) {
        $parts = $test[0] -split " "
        if (-not (Test-Path (Join-Path $ROOT $parts[0]))) { continue }
        Push-Location $ROOT
        & $PY $PyPrefix -I @parts *>> $log
        $rc = $LASTEXITCODE
        Pop-Location
        if ($rc -ne 0) { Fail ($test[1] + " (see Saved\Check\python.log)") }
    }
}

function Tests {
    Step "Automation tests ($Tests)"
    # As in check.sh: a build made while the editor is open leaves a numbered UnrealEditor-Wattlands-000N.dll
    # and a manifest that still names an older one, so the tests would run against old code
    $bin = Join-Path $ROOT "Binaries\Win64"
    $manifest = Join-Path $bin "UnrealEditor.modules"
    $newest = Get-ChildItem $bin -Filter "UnrealEditor-Wattlands-0*.dll" -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($newest -and (Test-Path $manifest)) {
        $text = [System.IO.File]::ReadAllText($manifest) -replace '("Wattlands": ")[^"]*"', ('${1}' + $newest.Name + '"')
        [System.IO.File]::WriteAllText($manifest, $text)
    }
    $log = Join-Path $OUT "tests.log"
    $fit = Join-Path $OUT "fit-selftest.fit"
    if (Test-Path $fit) { Remove-Item $fit }    # only a fresh run may write it
    $cmdArgs = @("`"$PROJECT`"", "-ExecCmds=`"Automation RunTests $Tests; Quit`"", "-unattended", "-nopause",
                 "-nullrhi", "-nosound", "-nosplash", "-abslog=`"$log`"")
    # Time limit as in check.sh: a run that waits for mesh builds hangs forever otherwise
    $proc = Start-Process -FilePath $EDITOR_CMD -ArgumentList $cmdArgs -PassThru -NoNewWindow
    if (-not $proc.WaitForExit(900000)) {
        $proc.Kill()
        Fail "automation tests hang (aborted after 15 min)"
        return
    }
    $passed = @(Select-String -Path $log -Pattern "Result=\{Success\}").Count
    $failed = @(Select-String -Path $log -Pattern "Result=\{(Fail|Error)").Count
    Write-Host "  passed: $passed, failed: $failed"
    if ($passed -eq 0) { Fail "no automation tests ran (filter $Tests?)" }
    if ($failed -gt 0) { Fail "$failed automation tests failed (see Saved\Check\tests.log)" }
    # Without the last line the editor crashed mid-run (earlier tests can still report success). A failing
    # test ends the editor with exit code 1 as well, so the line only counts when no test failed (check.sh)
    if ($failed -eq 0 -and -not (Select-String -Path $log -Pattern "TEST COMPLETE. EXIT CODE: 0" -Quiet)) {
        Fail "automation run did not finish cleanly (crash?)"
    }
    # Only a run that includes Wattlands.Ride.Fit writes the file; fit_check.py then parses it (as check.sh)
    if ($PY) {
        if (Test-Path $fit) {
            & $PY $PyPrefix -I -W error::DeprecationWarning (Join-Path $ROOT "Scripts\fit_check.py") $fit *>> (Join-Path $OUT "python.log")
            if ($LASTEXITCODE -ne 0) { Fail "FIT export (fit_check.py, written by Wattlands.Ride.Fit)" }
        } elseif ("Wattlands.Ride.Fit" -like "*$Tests*") {    # UE matches the filter as a substring
            Fail "FIT export: Wattlands.Ride.Fit wrote no file"
        }
    }
}

function Package {
    Step "Build game"
    # -NoUBTMakefiles: UBT resolves the Workouts/*.zwo wildcard (RuntimeDependencies in Wattlands.Build.cs)
    # only when it writes its makefile; without a fresh one the package carries the old workout list.
    & (Join-Path $BATCH "Build.bat") Wattlands Win64 Development -project="$PROJECT" -NoUBTMakefiles -WaitMutex *> (Join-Path $OUT "build.log")
    if ($LASTEXITCODE -ne 0) { Fail "game build failed (see Saved\Check\build.log)"; return }

    Step "Cook and assemble"
    & (Join-Path $BATCH "RunUAT.bat") BuildCookRun -project="$PROJECT" -noP4 -platform=Win64 `
        -clientconfig=Development -skipbuild -cook -stage -pak -unattended -utf8output *> (Join-Path $OUT "package.log")
    if ($LASTEXITCODE -ne 0) { Fail "cook failed (see Saved\Check\package.log)"; return }

    $staged = Join-Path $ROOT "Saved\StagedBuilds\Windows"
    # The exe, not only the folder: a stale staging tree from an earlier run would otherwise be zipped
    if (-not (Test-Path (Join-Path $staged "Wattlands.exe"))) {
        Fail "nothing usable staged in Saved\StagedBuilds\Windows (see Saved\Check\package.log)"; return
    }
    $dist = Join-Path $ROOT "Dist\Windows"
    $version = (Select-String -Path (Join-Path $ROOT "Config\DefaultGame.ini") -Pattern "^ProjectVersion=").Line -replace "^ProjectVersion=", "" -replace "[;#].*$", ""
    if (-not $version) { Fail "no ProjectVersion in Config\DefaultGame.ini"; return }
    if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    Copy-Item (Join-Path $staged "*") $dist -Recurse -Force
    if (-not $?) { Fail "copy from Saved\StagedBuilds\Windows failed"; return }
    # As package_mac.sh: the UDP trainer bridge rides along, otherwise the zip fits no real trainer
    Copy-Item (Join-Path $ROOT "Scripts\trainer_bridge.py") $dist
    if (-not $?) { Fail "copy of Scripts\trainer_bridge.py failed"; return }
    # 98.1: CC BY 4.0 (Sketchfab signs) requires the credit wherever the build is shared
    Copy-Item (Join-Path $ROOT "CREDITS.md") $dist
    if (-not $?) { Fail "copy of CREDITS.md failed"; return }
    Write-Host "  $version"
    Step "Archive"
    $zip = Join-Path $ROOT "Dist\wattlands-$version-win64.zip"
    Get-ChildItem (Join-Path $ROOT "Dist") -Filter "wattlands-*-win64.zip" -ErrorAction SilentlyContinue | Remove-Item
    # ZipFile rather than Compress-Archive: the 1.4 GB package takes a minute instead of half an hour
    try {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [System.IO.Compression.ZipFile]::CreateFromDirectory($dist, $zip)
    } catch {
        Fail ("zip failed: " + $_); return
    }
    if (-not (Test-Path $zip)) { Fail "no Dist\wattlands-$version-win64.zip"; return }
    Write-Host ("  " + $dist + " (zip: Dist\wattlands-$version-win64.zip)")
}

switch ($Task) {
    "check" { Build; Python; Tests }
    "package" { Package }
}

if ($Failed.Count -gt 0) {
    Write-Host ("Check red: " + $Failed.Count + " errors") -ForegroundColor Red
    exit 1
}
Write-Host "Check green" -ForegroundColor Green
exit 0
