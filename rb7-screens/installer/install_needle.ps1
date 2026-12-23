# Adds rekordbox's needle search control to a DDJ-RZX mapping file (run as
# administrator, with rekordbox closed). The original file is kept next to it
# as .bak the first time this runs against it.
#
#   install_needle.ps1                              # rekordbox 7.3.0 (default)
#   install_needle.ps1 -Version 'rekordbox 7.2.20'
#   install_needle.ps1 -File 'C:\path\to\DDJ-RZX.midi.csv'
param([string]$Version = 'rekordbox 7.3.0', [string]$File)

$f = if ($File) { $File } else { "C:\Program Files\rekordbox\$Version\MidiMappings\DDJ-RZX.midi.csv" }
if (-not (Test-Path $f)) { "not found: $f"; exit 1 }

# The two lines to add. NeedleSearch must be KnobSliderHiRes (a 14-bit control:
# this CC plus CC+0x20 for the low byte, same as every other hi-res control in
# rekordbox's own mapping, e.g. CFXParameterCH1 at B617/B637) - an earlier
# version of this script typed it "Value" (a plain 7-bit control), which
# rekordbox accepted into the mapping without complaint but never actually
# acted on: it read only the high 7 bits and ignored the low-byte message
# entirely, so dragging never moved the position. NeedleSearch+Touch (the
# finger-down note) is unaffected either way, a plain Button.
$needle = 'NeedleSearch,NeedleSearch,KnobSliderHiRes,BC5B,0,1,2,3,,,,,,Fast,Needle Search slide'
$touch = '#,NeedleSearch+Touch,Button,9C5B,0,1,2,3,,,,,,,Needle Search touch'

$lines = [IO.File]::ReadAllLines($f)
$already = $lines | Where-Object { $_ -like 'NeedleSearch,NeedleSearch,*' }
if ($already -and $already -like '*KnobSliderHiRes*') { "already added, correctly"; exit 0 }

if (-not (Test-Path "$f.bak")) { Copy-Item $f "$f.bak" }

if ($already) {
    # replace the old, wrongly-typed line in place rather than adding a second one
    $lines = $lines | ForEach-Object { if ($_ -like 'NeedleSearch,NeedleSearch,*') { $needle } else { $_ } }
    [IO.File]::WriteAllText($f, (($lines -join "`r`n") + "`r`n"), (New-Object Text.UTF8Encoding($false)))
    "needle search fixed (was typed Value, now KnobSliderHiRes)"
} else {
    $old = [IO.File]::ReadAllText($f)
    if (-not $old.EndsWith("`n")) { $old += "`r`n" }
    [IO.File]::WriteAllText($f, $old + $needle + "`r`n" + $touch + "`r`n", (New-Object Text.UTF8Encoding($false)))
    "needle search added"
}
