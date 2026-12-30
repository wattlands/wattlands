# Windows counterpart of Scripts/check.sh and Scripts/package_mac.sh (PLAN 12.3).
#   .\Scripts\windows.ps1 check              build without warnings, automation tests, Python selftests
#   .\Scripts\windows.ps1 check -Tests Wattlands.Hud
#   .\Scripts\windows.ps1 package            build, cook, stage; puts Dist\Windows and its installer there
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
$UE = if ($env:UE_ROOT) { $env:UE_ROOT } else { "C:\Program Files\Epic Games\UE_5.9" }
$BATCH = Join-Path $UE "Engine\Build\BatchFiles"
$EDITOR_CMD = Join-Path $UE "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$PY = $null
$PyPrefix = @()
foreach ($candidate in @(@("py", "-3"), @("python", ""))) {
    # The full path of the exe: a bare "python" would call the function Python below, functions win over programs
    $exe = Get-Command $candidate[0] -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($exe) {
        $PY = $exe.Source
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
    $oldest = Join-Path $UE "Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe"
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
    # Asked for first: the missing compiler must not show up after an hour of cooking
    $iscc = foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles, (Join-Path $env:LOCALAPPDATA "Programs"))) {
        foreach ($folder in @("Inno Setup 7", "Inno Setup 6")) { Join-Path $base "$folder\ISCC.exe" }
    }
    $iscc = $iscc | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $iscc) { Fail "Inno Setup not found: winget install --id JRSoftware.InnoSetup -e -s winget"; return }

    # The cook runs in the editor: without the project's editor module RunUAT stops at WattlandsEditor.target
    Step "Build editor"
    & (Join-Path $BATCH "Build.bat") WattlandsEditor Win64 Development -project="$PROJECT" -WaitMutex *> (Join-Path $OUT "build-editor.log")
    if ($LASTEXITCODE -ne 0) { Fail "editor build failed (see Saved\Check\build-editor.log)"; return }

    Step "Build game"
    # -NoUBTMakefiles: UBT resolves the Workouts/*.zwo wildcard (RuntimeDependencies in Wattlands.Build.cs)
    # only when it writes its makefile; without a fresh one the package carries the old workout list.
    & (Join-Path $BATCH "Build.bat") Wattlands Win64 Development -project="$PROJECT" -NoUBTMakefiles -WaitMutex *> (Join-Path $OUT "build.log")
    if ($LASTEXITCODE -ne 0) { Fail "game build failed (see Saved\Check\build.log)"; return }

    # 130.7: content packs on Windows (Docs/konzept-inhalt-download.md): the base cook is chunked like in
    # package_mac.sh (lists, chunk-mode on around the cook, off again in finally). Dist\Content\windows is the
    # folder of https://wattlands.fun/content/windows/; Dist\Windows and the installer carry only chunk 0 (Core).
    if (-not $PY) { Fail "content packs need Python (py -3 or python in PATH)"; return }
    $cp = Join-Path $ROOT "Scripts\content_package.py"
    $staged = Join-Path $ROOT "Saved\StagedBuilds\Windows"
    # A staging tree from an earlier run must not pass for this one (as package_mac.sh); before chunk-mode on,
    # so an abort while deleting cannot leave bGenerateChunks in the ini
    if (Test-Path $staged) { Remove-Item $staged -Recurse -Force }
    Step "Content pack lists"
    & $PY $PyPrefix -I $cp lists
    if ($LASTEXITCODE -ne 0) { Fail "content_package.py lists failed"; return }
    & $PY $PyPrefix -I $cp chunk-mode on
    if ($LASTEXITCODE -ne 0) { Fail "content_package.py chunk-mode on failed"; return }

    Step "Cook and assemble"
    $cook = 1
    $unhook = 0
    try {
        & (Join-Path $BATCH "RunUAT.bat") BuildCookRun -project="$PROJECT" -noP4 -platform=Win64 `
            -clientconfig=Development -skipbuild -cook -stage -pak -prereqs -unattended -utf8output `
            "-AdditionalCookerOptions=-DisablePlugins=AllToolsets,MCPClientToolset,AIModuleToolset" *> (Join-Path $OUT "package.log")  # as package_mac.sh
        $cook = $LASTEXITCODE
    } finally {
        # the ini must never keep bGenerateChunks after this run, whatever the cook did
        & $PY $PyPrefix -I $cp chunk-mode off
        $unhook = $LASTEXITCODE
    }
    if ($unhook -ne 0) { Fail "content_package.py chunk-mode off failed"; return }
    if ($cook -ne 0) { Fail "cook failed (see Saved\Check\package.log)"; return }

    # The exe, not only the folder: a stale staging tree from an earlier run would otherwise be packaged
    if (-not (Test-Path (Join-Path $staged "Wattlands.exe"))) {
        Fail "nothing usable staged in Saved\StagedBuilds\Windows (see Saved\Check\package.log)"; return
    }
    # 127.3: read at runtime; without it the Coast is a fallback lap (world_package.py check-base on the Mac)
    if (-not (Test-Path (Join-Path $staged "Wattlands\Scripts\coast_network.json"))) {
        Fail "Scripts\coast_network.json not staged (RuntimeDependencies in Wattlands.Build.cs)"; return
    }
    # Wattlands.exe starts this installer on a PC without the VC++ runtime (-prereqs above)
    if (-not (Test-Path (Join-Path $staged "Engine\Extras\Redist\en-us\vc_redist.x64.exe"))) {
        Fail "vc_redist.x64.exe not staged (-prereqs)"; return
    }
    # Without SM6 the cook drops all Nanite data (WindowsTargetSettings in Config\DefaultEngine.ini)
    if (-not (Select-String -Path (Join-Path $staged "Manifest_UFSFiles_Win64.txt") -Pattern "PCD3D_SM6" -Quiet)) {
        Fail "no SM6 shaders staged (WindowsTargetSettings in Config\DefaultEngine.ini)"; return
    }
    $dist = Join-Path $ROOT "Dist\Windows"
    $version = (Select-String -Path (Join-Path $ROOT "Config\DefaultGame.ini") -Pattern "^ProjectVersion=").Line -replace "^ProjectVersion=", "" -replace "[;#].*$", ""
    if (-not $version) { Fail "no ProjectVersion in Config\DefaultGame.ini"; return }
    Step "Content packs"
    & $PY $PyPrefix -I $cp dist $version $staged (Join-Path $ROOT "Dist\Content\windows")
    if ($LASTEXITCODE -ne 0) { Fail "content_package.py dist failed"; return }
    if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    Copy-Item (Join-Path $staged "*") $dist -Recurse -Force
    if (-not $?) { Fail "copy from Saved\StagedBuilds\Windows failed"; return }
    # 130.4: the packs were just copied to Dist\Content\windows; only chunk 0 (Core) and the global container
    # stay in the app folder, so it boots to the loading screen without any pack
    $paksDir = Join-Path $dist "Wattlands\Content\Paks"
    Get-ChildItem $paksDir -Filter "pakchunk*-Windows.*" -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -notlike "pakchunk0-*" } | Remove-Item -Force
    foreach ($name in @("pakchunk0-Windows.pak", "pakchunk0-Windows.ucas", "pakchunk0-Windows.utoc", "global.ucas", "global.utoc")) {
        if (-not (Test-Path (Join-Path $paksDir $name))) { Fail "core pak $name missing in Dist\Windows\Wattlands\Content\Paks"; return }
    }
    # Remove-Item under "Continue" can fail quietly (file still held); a pack left in the installer must not pass
    $left = Get-ChildItem $paksDir -Filter "pakchunk*-Windows.*" -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -notlike "pakchunk0-*" }
    if ($left) { Fail ("pack paks left in Dist\Windows: " + (($left | ForEach-Object { $_.Name }) -join ", ")); return }
    # The debug symbols (400 MB) stay out of the installer; keep the folder, crash reports of this build need the file
    # under its own name (debuggers look for the name stored in the exe)
    $symbols = Join-Path $ROOT "Dist\Symbols\$version-win64"
    New-Item -ItemType Directory -Force -Path $symbols | Out-Null
    Move-Item (Join-Path $dist "Wattlands\Binaries\Win64\Wattlands.pdb") $symbols -Force
    if (-not $?) { Fail "move of Wattlands.pdb failed"; return }
    # Profile, rides and packs go to %LOCALAPPDATA%\Wattlands\Saved instead of the program folder, where an update
    # that deletes the old folder would take them along: FApp::IsInstalled() looks for this file, a Development
    # build is not "installed" by itself. The engine's own settings move to %LOCALAPPDATA%\UnrealEngine with it.
    $marker = Join-Path $dist "Engine\Build\InstalledProjectBuild.txt"
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $marker) | Out-Null
    Set-Content -Path $marker -Value "Wattlands/Wattlands.uproject" -Encoding Ascii
    if (-not (Test-Path $marker)) { Fail "InstalledProjectBuild.txt not written"; return }
    # As package_mac.sh: the UDP trainer bridge rides along, otherwise the package fits no real trainer
    Copy-Item (Join-Path $ROOT "Scripts\trainer_bridge.py") $dist
    if (-not $?) { Fail "copy of Scripts\trainer_bridge.py failed"; return }
    # 98.1: CC BY 4.0 (Sketchfab signs) requires the credit wherever the build is shared
    Copy-Item (Join-Path $ROOT "CREDITS.md") $dist
    if (-not $?) { Fail "copy of CREDITS.md failed"; return }
    Write-Host "  $version"
    Step "Installer"
    $setup = Join-Path $ROOT "Dist\wattlands-$version-win64-setup.exe"
    Get-ChildItem (Join-Path $ROOT "Dist") -Filter "wattlands-*-win64-setup.exe" -ErrorAction SilentlyContinue | Remove-Item
    & $iscc "/DAppVer=$version" "/DSourceDir=$dist" ("/DOutDir=" + (Join-Path $ROOT "Dist")) (Join-Path $PSScriptRoot "windows_installer.iss") *> (Join-Path $OUT "installer.log")
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $setup)) { Fail "installer failed (see Saved\Check\installer.log)"; return }
    Write-Host "  Dist\wattlands-$version-win64-setup.exe"

    # The content packs as one file to copy to the Mac; unpacked in Dist/Content it gives the folder windows/.
    # Stored, not compressed: the packs are already
    Step "Content archive"
    $contentZip = Join-Path $ROOT "Dist\wattlands-$version-win64-content.zip"
    Get-ChildItem (Join-Path $ROOT "Dist") -Filter "wattlands-*-win64-content.zip" -ErrorAction SilentlyContinue | Remove-Item
    try {
        # PowerShell 5.1 would write "\" into the entry names; the zip format wants "/"
        [System.AppContext]::SetSwitch("Switch.System.IO.Compression.ZipFile.UseBackslash", $false)
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [System.IO.Compression.ZipFile]::CreateFromDirectory((Join-Path $ROOT "Dist\Content\windows"), $contentZip,
            [System.IO.Compression.CompressionLevel]::NoCompression, $true)
    } catch {
        Fail ("content zip failed: " + $_); return
    }
    if (-not (Test-Path $contentZip)) { Fail "no Dist\wattlands-$version-win64-content.zip"; return }
    Write-Host "  Dist\wattlands-$version-win64-content.zip"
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
