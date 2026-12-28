param([switch]$SkipTests)

# Incremental build for LightAPM (invoked by scripts\build.bat).
# Objects compile once into build\obj\ with -MMD dependency files, recompile
# only when their source or a tracked header changes, and link only when an
# input changed. Missing objects compile in parallel. Delete build\obj to
# force a cold compile.
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$Build = Join-Path $Root 'build'
if (-not (Test-Path $Build)) { New-Item -ItemType Directory -Force -Path $Build | Out-Null }
$objDir = Join-Path $Build 'obj'
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

$cxxflags = @('-std=c++17','-O2','-Wall','-Wextra','-DUNICODE','-D_UNICODE',
    '-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00','-Isrc','-Isrc/core','-Isrc/platform','-Isrc/ui')
$appLibs = @('-lgdiplus','-ldwrite','-lgdi32','-luser32','-lshell32','-ladvapi32',
    '-lole32','-loleaut32','-luuid','-lpdh','-ldxgi','-lwinhttp','-lbcrypt')

function Assert-NoDynamicRuntimeDlls([string]$exe) {
    $out = & objdump -p $exe 2>&1
    if ($LASTEXITCODE -ne 0) { throw "objdump failed for $exe" }
    $bad = @()
    foreach ($line in $out) {
        if ($line -match '^\s*DLL Name:\s*(.+)$') {
            $name = $Matches[1].Trim()
            if ($name -match '^(libwinpthread|libgcc_s|libstdc\+\+)') { $bad += $name }
        }
    }
    if ($bad.Count -gt 0) {
        throw "dynamic MinGW runtime import in $exe`: $($bad -join ', ') (link with -static)"
    }
}

function Get-ObjPath([string]$src) {
    $rel = $src.Replace($Root + '\', '')
    $name = ($rel -replace '[\\/:\.]', '_')
    return Join-Path $objDir ($name + '.o')
}

function Test-NeedsRebuild([string]$src, [string]$obj) {
    if (-not (Test-Path $obj)) { return $true }
    $objTime = (Get-Item $obj).LastWriteTime
    if ((Get-Item $src).LastWriteTime -gt $objTime) { return $true }
    $dep = $obj -replace '\.o$', '.d'
    if (-not (Test-Path $dep)) { return $true }
    $text = (Get-Content $dep -Raw) -replace '\\\r?\n', ' '
    $colon = $text.IndexOf(':')
    if ($colon -lt 0) { return $true }
    foreach ($token in ($text.Substring($colon + 1) -split '\s+' | Where-Object { $_ })) {
        $depPath = $token.Trim('"')
        if ((Test-Path $depPath) -and ((Get-Item $depPath).LastWriteTime -gt $objTime)) {
            return $true
        }
    }
    return $false
}

function Build-Objects([string[]]$sources, [string]$label) {
    $objects = @()
    $cores = [Environment]::ProcessorCount
    $jobCount = [Math]::Min(8, [Math]::Max(1, $cores))
    $running = @()
    $failed = $null
    $rebuilt = 0
    foreach ($src in $sources) {
        $full = Join-Path $Root $src
        $obj = Get-ObjPath $full
        $objects += $obj
        if (-not (Test-NeedsRebuild $full $obj)) { continue }
        while ($running.Count -ge $jobCount) {
            $running = @($running | Where-Object { -not $_.Process.HasExited })
            if ($running.Count -ge $jobCount) { Start-Sleep -Milliseconds 20 }
        }
        Write-Host "  CXX $src"
        $dep = $obj -replace '\.o$', '.d'
        $argsList = @($cxxflags) + @('-MMD','-MP','-MF',$dep,'-c',$full,'-o',$obj)
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = 'g++'
        $psi.Arguments = (($argsList | ForEach-Object { if ($_ -match '[\s"]') { '"' + ($_ -replace '"','\"') + '"' } else { $_ } }) -join ' ')
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $false
        $proc = [System.Diagnostics.Process]::Start($psi)
        $running += [PSCustomObject]@{ Process = $proc; Source = $src }
        $rebuilt++
    }
    foreach ($job in $running) {
        $job.Process.WaitForExit()
        if ($job.Process.ExitCode -ne 0 -and -not $failed) { $failed = $job.Source }
    }
    if ($failed) { throw "compile failed: $failed" }
    Write-Host "$label`: $rebuilt recompiled, $($sources.Count) total"
    return $objects
}

function Test-NeedsLink([string]$exe, [string[]]$inputs) {
    if (-not (Test-Path $exe)) { return $true }
    $exeTime = (Get-Item $exe).LastWriteTime
    foreach ($i in $inputs) {
        if ((Test-Path $i) -and ((Get-Item $i).LastWriteTime -gt $exeTime)) { return $true }
    }
    return $false
}

function Needs-Resource([string]$out, [string[]]$inputs) {
    if (-not (Test-Path $out)) { return $true }
    $t = (Get-Item $out).LastWriteTime
    foreach ($i in $inputs) {
        if ((Test-Path $i) -and ((Get-Item $i).LastWriteTime -gt $t)) { return $true }
    }
    return $false
}

# ---- Resources ----
$res = Join-Path $Build 'LightAPM.res'
if (Needs-Resource $res @('resources\LightAPM.rc', 'resources\lightapm.ico', 'src\app_version.h', 'src\app.manifest')) {
    Write-Host '  RC resources\LightAPM.rc'
    & windres -I src resources\LightAPM.rc -O coff -o $res
    if ($LASTEXITCODE -ne 0) { throw 'resource compile failed' }
}

# ---- Application ----
$coreSources = @(Get-ChildItem 'src\core' -Filter '*.cpp' | ForEach-Object { 'src\core\' + $_.Name })
$platformSources = @(Get-ChildItem 'src\platform' -Filter '*.cpp' | ForEach-Object { 'src\platform\' + $_.Name })
$uiSources = @(Get-ChildItem 'src\ui' -Filter '*.cpp' | ForEach-Object { 'src\ui\' + $_.Name })
$coreObjs = Build-Objects $coreSources 'core'
$platformObjs = Build-Objects $platformSources 'platform'
$uiObjs = Build-Objects $uiSources 'ui'
$mainObjs = Build-Objects @('src\main.cpp', 'src\app.cpp') 'main'

$appExe = Join-Path $Build 'LightAPM.exe'
$appInputs = @($mainObjs) + @($coreObjs) + @($platformObjs) + @($uiObjs) + @($res)
if (Test-NeedsLink $appExe $appInputs) {
    Write-Host '  LINK build\LightAPM.exe'
    $linkArgs = @($appInputs) + @('-o', $appExe)
    & g++ @cxxflags '-municode' '-mwindows' '-static' '-specs=scripts\no-default-manifest.specs' `
        @linkArgs @appLibs
    if ($LASTEXITCODE -ne 0) { throw 'app link failed' }
    Assert-NoDynamicRuntimeDlls $appExe
} else {
    Write-Host 'app up to date'
}

# Agent DEV sandbox copy (warn, never fail when a running DEV holds it locked).
try {
    Copy-Item -LiteralPath $appExe -Destination (Join-Path $Build 'LightAPM-DEV.exe') -Force -ErrorAction Stop
} catch {
    Write-Warning 'WARNING: could not refresh build\LightAPM-DEV.exe (locked by a running DEV instance?)'
}

if ($SkipTests) { Write-Host 'BUILD_OK'; exit 0 }

# ---- Pure tests ----
$testObjs = Build-Objects @('src\tests\test_main.cpp') 'test_main'
$testExe = Join-Path $Build 'LightAPM-tests.exe'
$utilObj = @()
for ($i = 0; $i -lt $platformSources.Count; $i++) {
    if ($platformSources[$i] -eq 'src\platform\util.cpp') { $utilObj += $platformObjs[$i] }
}
$testInputs = @($testObjs) + @($coreObjs) + @($utilObj)
if (Test-NeedsLink $testExe $testInputs) {
    Write-Host '  LINK build\LightAPM-tests.exe'
    $linkArgs = @($testInputs) + @('-o', $testExe)
    & g++ @cxxflags '-static' @linkArgs @('-lshell32', '-lole32')
    if ($LASTEXITCODE -ne 0) { throw 'tests link failed' }
    Assert-NoDynamicRuntimeDlls $testExe
}
& $testExe
if ($LASTEXITCODE -ne 0) { throw 'tests failed' }

# ---- Windowless render harness (unity-includes main_window.cpp and tray_panel.cpp) ----
$renderObjs = Build-Objects @('src\tests\render_windows.cpp') 'render'
$uiWithoutMain = @()
for ($i = 0; $i -lt $uiSources.Count; $i++) {
    $n = Split-Path $uiSources[$i] -Leaf
    if ($n -notin @('main_window.cpp', 'tray_panel.cpp')) { $uiWithoutMain += $uiObjs[$i] }
}
$renderExe = Join-Path $Build 'test_render.exe'
$renderInputs = @($renderObjs) + @($mainObjs | Where-Object { $_ -notmatch 'src_main_cpp' }) + @($coreObjs) + @($platformObjs) + @($uiWithoutMain)
if (Test-NeedsLink $renderExe $renderInputs) {
    Write-Host '  LINK build\test_render.exe'
    $linkArgs = @($renderInputs) + @('-o', $renderExe)
    & g++ @cxxflags '-static' @linkArgs @appLibs
    if ($LASTEXITCODE -ne 0) { throw 'render link failed' }
    Assert-NoDynamicRuntimeDlls $renderExe
}

# ---- Setup ----
$setupRes = Join-Path $Build 'LightAPM-Setup.res'
if (Needs-Resource $setupRes @('src\setup\setup.rc', 'src\setup\setup.manifest', 'src\app_version.h', 'resources\lightapm.ico', $appExe)) {
    Write-Host '  RC src\setup\setup.rc'
    Push-Location 'src\setup'
    try {
        & windres -I (Join-Path $Root 'src') setup.rc -O coff -o $setupRes
        if ($LASTEXITCODE -ne 0) { throw 'setup resource compile failed' }
    } finally { Pop-Location }
}
$setupObjs = Build-Objects @('src\setup\setup.cpp') 'setup'
$setupUiObjs = @()
for ($i = 0; $i -lt $uiSources.Count; $i++) {
    $n = Split-Path $uiSources[$i] -Leaf
    if ($n -in @('theme.cpp', 'text.cpp', 'gfx.cpp')) { $setupUiObjs += $uiObjs[$i] }
}
$setupExe = Join-Path $Build 'LightAPM-Setup.exe'
$setupInputs = @($setupObjs) + @($setupUiObjs) + @($setupRes)
if (Test-NeedsLink $setupExe $setupInputs) {
    Write-Host '  LINK build\LightAPM-Setup.exe'
    $linkArgs = @($setupInputs) + @('-o', $setupExe)
    & g++ @cxxflags '-municode' '-mwindows' '-static' '-specs=scripts\no-default-manifest.specs' `
        @linkArgs @('-lgdiplus', '-ldwrite', '-lgdi32', '-luser32', '-lshell32', '-ladvapi32', '-lole32', '-loleaut32', '-luuid')
    if ($LASTEXITCODE -ne 0) { throw 'setup link failed' }
    Assert-NoDynamicRuntimeDlls $setupExe
}

Write-Host 'BUILD_OK'
