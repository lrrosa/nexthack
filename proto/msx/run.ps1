# Runs a prototype ROM in openMSX headless (renderer none, muted, unthrottled)
# and prints what the Tcl script read back. openMSX gets its own home/user-data
# dir under %TEMP%, so the user's openMSX settings are never read or written;
# machines other than C-BIOS need their system ROMs in
# <UserData>\share\systemroms (openMSX finds them by SHA1).
#   -DiskA  gives drive A a fresh, empty host directory (openMSX DirAsDSK):
#           what the MSX saves lands there as a plain file, checked by the
#           caller. Its path is printed as diska=...
param(
    [string]$Machine  = 'C-BIOS_MSX1_BR',
    [string]$Rom      = (Join-Path $PSScriptRoot 'proto.rom'),
    [switch]$DiskA,
    [string]$OpenMSX  = 'F:\jogos\emuladores\MSX\openmsx\openmsx.exe',
    [string]$UserData = (Join-Path $env:TEMP 'nexthack-openmsx'),
    [int]$TimeoutSec  = 240
)
$ErrorActionPreference = 'Stop'
$share = Join-Path $UserData 'share'
New-Item -ItemType Directory -Force $share | Out-Null
@'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE settings SYSTEM 'settings.dtd'>
<settings>
  <settings>
    <setting id="renderer">none</setting>
    <setting id="mute">true</setting>
    <setting id="throttle">false</setting>
    <setting id="save_settings_on_exit">false</setting>
  </settings>
</settings>
'@ | Set-Content -Encoding UTF8 (Join-Path $share 'settings.xml')

function Get-Sym([string]$map, [string]$name) {
    $m = Select-String -Path $map -Pattern ('^' + [regex]::Escape($name) + '\s+= \$([0-9A-F]+)') |
         Select-Object -First 1
    if ($m) { [Convert]::ToInt32($m.Matches[0].Groups[1].Value, 16) }
}

# proto.rom reports through `res` (test.tcl), disk.rom through r2[] (words.tcl)
$base = [IO.Path]::GetFileNameWithoutExtension($Rom)
$map = Join-Path (Split-Path $Rom) "$base.map"
$r2 = Get-Sym $map '_r2'
if ($r2) {
    $script = 'words.tcl'
    $env:PROTO_RES = $r2
    $env:PROTO_NAMES = Get-Sym $map '_r2_names'
} else {
    $script = 'test.tcl'
    $env:PROTO_RES = Get-Sym $map '_res'
}
if (-not $env:PROTO_RES) { throw "no result symbol in $map" }
$out = Join-Path $UserData "result-$base-$Machine.txt"
Remove-Item -ErrorAction SilentlyContinue $out

$env:OPENMSX_HOME      = $UserData
$env:OPENMSX_USER_DATA = $share
$env:PROTO_OUT = $out -replace '\\', '/'
$args = @('-machine', $Machine, '-carta', $Rom, '-romtype', 'ASCII16')
if ($DiskA) {
    $disk = Join-Path $UserData "diska-$base-$Machine"
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $disk
    New-Item -ItemType Directory $disk | Out-Null
    $args += @('-diska', $disk)
    "diska=$disk"
}
$args += @('-script', (Join-Path $PSScriptRoot $script))
$p = Start-Process -FilePath $OpenMSX -ArgumentList $args -PassThru -WindowStyle Hidden
if (-not $p.WaitForExit($TimeoutSec * 1000)) {
    $p.Kill(); throw "openMSX did not finish in $TimeoutSec s"
}
if (-not (Test-Path $out)) { throw "no result file (openMSX exit $($p.ExitCode))" }
Get-Content $out
