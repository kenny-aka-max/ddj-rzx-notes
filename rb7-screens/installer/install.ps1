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
    $mapping = Join-Path $dir 'MidiMappings\DDJ-RZX.midi.csv'
    if (Test-Path $mapping) {
        & (Join-Path $PSScriptRoot 'install_needle.ps1') -File $mapping | ForEach-Object { Write-Host "  $_" }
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
            foreach ($f in $files) { Remove-Item (Join-Path $version.FullName $f) -ErrorAction SilentlyContinue }
            if (Test-Path $backup) { Move-Item $backup $target }
            Write-Host 'Removed.'
        } else { Write-Host 'Our version.dll is not installed here.' }
    } else { throw 'No such choice.' }
} catch { Write-Host "Failed: $($_.Exception.Message)" }
Read-Host 'Enter to close'
