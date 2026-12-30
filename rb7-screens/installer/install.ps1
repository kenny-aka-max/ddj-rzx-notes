# Installs or removes the DDJ-RZX screens (version.dll) for a rekordbox 7 version.
# -Install 'rekordbox 7.3.0' installs without asking (run as administrator).
param([string]$Root = "$env:ProgramFiles\rekordbox", [switch]$List, [string]$Install)
$ErrorActionPreference = 'Stop'
$dll = Join-Path $PSScriptRoot 'version.dll'
$files = 'rzx.ini', 'rzx.log', 'rzx_mapping.csv'    # kept beside version.dll

function Test-Ours($path) {
    $text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($path))
    $text.Contains('rzx_mapping.csv') -or $text.Contains('rzx_profile')    # ours, new or old
}
function Install-Into($dir) {
    $target = Join-Path $dir 'version.dll'
    if ((Test-Path $target) -and -not (Test-Ours $target)) { Copy-Item $target "$target.before_rzx" -Force; Write-Host "Existing version.dll kept as $target.before_rzx" }
    Copy-Item $dll $target -Force
    $ini = Join-Path $dir 'rzx.ini'
    if (-not (Test-Path $ini)) { Set-Content $ini -Encoding ascii -Value 'log=0', 'fps=60', 'needle_search=1', 'handshake=1' }
    # rekordbox runs as an ordinary user: let it write these three files only
    foreach ($f in $files) {
        $p = Join-Path $dir $f
        if (-not (Test-Path $p)) { New-Item -ItemType File $p | Out-Null }
        & icacls.exe $p /grant '*S-1-5-32-545:(M)' | Out-Null
    }
    # Needle search: rekordbox caches its compiled mapping keyed to this file's
    # own path/time, so a redirected copy (what the DLL tries at runtime) is
    # silently ignored. The two lines must be in the real file, added here
    # while we have admin rights (rekordbox itself never gets them).
    $map = Join-Path $dir 'MidiMappings\DDJ-RZX.midi.csv'
    if (Test-Path $map) {
        $text = [IO.File]::ReadAllText($map)
        if ($text -notmatch 'NeedleSearch,NeedleSearch,KnobSliderHiRes') {
            if (-not (Test-Path "$map.bak")) { Copy-Item $map "$map.bak" }
            if ($text -match 'NeedleSearch,NeedleSearch,') {
                $text = $text -replace 'NeedleSearch,NeedleSearch,[^\r\n]*', 'NeedleSearch,NeedleSearch,KnobSliderHiRes,BC5B,0,1,2,3,,,,,,Fast,Needle Search slide'
            } else {
                if (-not $text.EndsWith("`n")) { $text += "`r`n" }
                $text += "NeedleSearch,NeedleSearch,KnobSliderHiRes,BC5B,0,1,2,3,,,,,,Fast,Needle Search slide`r`n"
                $text += "#,NeedleSearch+Touch,Button,9C5B,0,1,2,3,,,,,,,Needle Search touch`r`n"
            }
            [IO.File]::WriteAllText($map, $text, (New-Object Text.UTF8Encoding($false)))
            Write-Host "Needle search added to $map"
        }
        # Effect pickers: rekordbox's own per-effect controls, which the stock
        # RZX mapping leaves out. CC BA 40.. (left, FX1) and BA 10.. (right, FX2) = effect (slot 1 only; rekordbox has no others), BA 00 / 01 = RELEASE FX type.
        $text = [IO.File]::ReadAllText($map)
        if ($text -notmatch 'FX2-1Select\.PITCHECHO,') {
            # drop lines an earlier test version added
            $text = $text -replace '(?m)^(FX[12]-\d(Select|On)\.|FX1-1Select,Browse\+FX1-1,Rotary,BA30|FX[12]ReleaseFXType,FX[12]ReleaseFx,Rotary,BA0[01])[^\n]*\n', ''
            if (-not (Test-Path "$map.bak")) { Copy-Item $map "$map.bak" }
            if (-not $text.EndsWith("`n")) { $text += "`r`n" }
            # in rekordbox's own order, as RZX_FX_NAMES in rzx_fx.h
            $fx = ('DELAY ECHO SPIRAL REVERB REVDELAY MTDELAY UPECHO DOWNECHO TRANS PAN FILTER FLANGER PHASER ' +
                   'SLIPROLL ROLL REVROLL ROBOT PITCH ENIGMAJET MOBIUSSAW MOBIUSTRI LOWCUTECHO PINGPONG HELIX ' +
                   'VINYLBRAKE STRETCH BPFECHO NOISE SPIRALUP REVERBUP HPFECHO LPFECHO CRUSHECHO SPIRALDOWN REVERBDOWN PITCHECHO') -split ' '
            foreach ($i in 0..($fx.Count - 1)) {
                $text += "FX1-1Select.$($fx[$i]),$($fx[$i]),Button,BA$('{0:X2}' -f (0x40 + $i)),,,,,,,,,,,FX select`r`n"
                $text += "FX2-1Select.$($fx[$i]),$($fx[$i]),Button,BA$('{0:X2}' -f (0x10 + $i)),,,,,,,,,,,FX select`r`n"
            }
            $text += "FX1ReleaseFXType,FX1ReleaseFx,Rotary,BA00,,,,,,,,,,,Select FX1 RELEASE FX type`r`n"
            $text += "FX2ReleaseFXType,FX2ReleaseFx,Rotary,BA01,,,,,,,,,,,Select FX2 RELEASE FX type`r`n"
            [IO.File]::WriteAllText($map, $text, (New-Object Text.UTF8Encoding($false)))
            Write-Host "Effect select controls added to $map"
        }
        # Stems by SHIFT + TRIM / HI / MID / LOW: the add-on sends these numbers.
        $text = [IO.File]::ReadAllText($map)
        if ($text -notmatch ',B04A,0,1,2,3,') {
            if (-not (Test-Path "$map.bak")) { Copy-Item $map "$map.bak" }
            if (-not $text.EndsWith("`n")) { $text += "`r`n" }
            $text += "ActivePartBass,ActivePartBass,Button,B04A,0,1,2,3,B04A,0,1,2,3,,Stem BASS mute`r`n"
            $text += "PartIsolatorVocal,PartIsolatorVocal,KnobSliderHiRes,B04D,0,1,2,3,,,,,,Fast,Stem VOCAL level`r`n"
            $text += "PartIsolatorInst,PartIsolatorInst,KnobSliderHiRes,B04E,0,1,2,3,,,,,,Fast,Stem INST level`r`n"
            $text += "PartIsolatorDrums,PartIsolatorDrums,KnobSliderHiRes,B04F,0,1,2,3,,,,,,Fast,Stem DRUMS level`r`n"
            [IO.File]::WriteAllText($map, $text, (New-Object Text.UTF8Encoding($false)))
            Write-Host "Stem controls added to $map"
        }
        # Beat loop sizes and key shift for the CDJ theme's menus. CC BC xx.
        $text = [IO.File]::ReadAllText($map)
        if ($text -notmatch ',BC20,0,1,2,3,') {
            if (-not (Test-Path "$map.bak")) { Copy-Item $map "$map.bak" }
            if (-not $text.EndsWith("`n")) { $text += "`r`n" }
            $names = 'BeatLoop1_16', 'BeatLoop1_8', 'BeatLoop1_4', 'BeatLoop1_2', 'BeatLoop1', 'BeatLoop2', 'BeatLoop4',
                     'BeatLoop8', 'KeyReset', 'SemitoneDown', 'SemitoneUp', 'KeySync'
            foreach ($k in 0..($names.Count - 1)) {
                $code = 'BC{0:X2}' -f (0x20 + $k)
                $text += "$($names[$k]),$($names[$k]),Button,$code,0,1,2,3,$code,0,1,2,3,,RZX screen`r`n"
            }
            [IO.File]::WriteAllText($map, $text, (New-Object Text.UTF8Encoding($false)))
            Write-Host "Beat loop and key controls added to $map"
        }
    }
}
function Get-State($dir) {
    $p = Join-Path $dir 'version.dll'
    if (-not (Test-Path $p)) { 'not installed' } elseif (Test-Ours $p) { 'installed' } else { 'has another version.dll' }
}

$known = 'rekordbox 7.2.20', 'rekordbox 7.3.0'    # built into version.dll
$found = @(Get-ChildItem $Root -Directory -ErrorAction SilentlyContinue |
    Where-Object { Test-Path (Join-Path $_.FullName 'rekordbox.exe') } | Sort-Object Name)

Write-Host 'Known versions:'
for ($i = 0; $i -lt $known.Count; $i++) {
    $v = $found | Where-Object Name -eq $known[$i]
    $state = if ($v) { Get-State $v.FullName } else { 'not on this PC' }
    Write-Host ("  {0}. {1} - {2}" -f ($i + 1), $known[$i], $state)
}
$otherNo = $known.Count + 1
Write-Host "  $otherNo. Other version (map it)"
if ($List) { exit 0 }
if ($Install) { Install-Into (Join-Path $Root $Install); Write-Host "Installed into $Install."; exit 0 }

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')
if (-not $admin) {
    Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Root', "`"$Root`""
    exit
}

function Read-Number($prompt, $max) {
    $n = 0
    if (-not [int]::TryParse((Read-Host $prompt), [ref]$n) -or $n -lt 1 -or $n -gt $max) { throw 'No such number.' }
    $n
}

try {
    $n = Read-Number 'Which one? (number)' $otherNo
    $other = $n -eq $otherNo
    if ($other) {
        $rest = @($found | Where-Object { $known -notcontains $_.Name })
        if (-not $rest) { throw "No other rekordbox version in $Root" }
        for ($i = 0; $i -lt $rest.Count; $i++) { Write-Host ("  {0}. {1} - {2}" -f ($i + 1), $rest[$i].Name, (Get-State $rest[$i].FullName)) }
        $version = $rest[(Read-Number 'Which folder? (number)' $rest.Count) - 1]
    } else {
        $version = $found | Where-Object Name -eq $known[$n - 1]
        if (-not $version) { throw "$($known[$n - 1]) is not on this PC." }
    }
    $target = Join-Path $version.FullName 'version.dll'
    $backup = "$target.before_rzx"
    $ask = if ($other) { '(I)nstall, (U)ninstall, or (F)ind addresses (after installing)' } else { '(I)nstall or (U)ninstall' }
    $what = Read-Host $ask

    if ($what -eq 'f' -and $other) {
        Write-Host 'Start this rekordbox in Performance mode, 4 decks.'
        Write-Host 'Load 4 DIFFERENT tracks, one on each deck.'
        Read-Host 'Enter when ready'
        & (Join-Path $PSScriptRoot 'rzx_find.exe')
        Write-Host 'Then restart rekordbox.'
    } elseif ($what -eq 'i' -or $what -eq 'u') {
        while (Get-Process rekordbox -ErrorAction SilentlyContinue) { Read-Host 'Close rekordbox, then press Enter' }
        if ($what -eq 'i') {
            Install-Into $version.FullName
            Write-Host 'Installed.'
            if ($other) { Write-Host 'Now run this again, choose Other version, then F.' }
        } elseif ((Test-Path $target) -and (Test-Ours $target)) {
            Remove-Item $target
            $map = Join-Path $version.FullName 'MidiMappings\DDJ-RZX.midi.csv'
            if (Test-Path "$map.bak") { Move-Item "$map.bak" $map -Force }    # the mapping as it was
            foreach ($f in $files | Where-Object { $_ -ne 'rzx.ini' }) { Remove-Item (Join-Path $version.FullName $f) -ErrorAction SilentlyContinue }
            if (Test-Path $backup) { Move-Item $backup $target }
            Write-Host 'Removed. Your settings (rzx.ini) are kept for the next install.'
        } else { Write-Host 'Our version.dll is not installed here.' }
    } else { throw 'No such choice.' }
} catch { Write-Host "Failed: $($_.Exception.Message)" }
Read-Host 'Enter to close'
