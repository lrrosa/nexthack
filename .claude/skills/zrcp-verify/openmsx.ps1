# openmsx.ps1 - run the MSX ROM headless in openMSX and dump the machine.
#
#   & openmsx.ps1 [-Machine C-BIOS_MSX1_BR] [-Seconds 12] [-Keys 'a'] [-After 3]
#
# openMSX runs with no window in sight, no sound and no throttle (renderer
# none, mute, and a desktop nobody sees: hiddendesk.ps1),
# from a home/user-data folder of its own under %TEMP%, so the user's openMSX
# settings are never read or written. Machines other than C-BIOS need their
# system ROMs in <UserData>\share\systemroms (openMSX finds them by SHA1).
# After -Seconds of emulated time it types -Keys (if any; steps split on '|',
# each followed by -After seconds), then writes to -Out: vram.bin, mem.bin (the CPU's 64 KB as mapped then),
# state.txt (pc, sp, the slot register, the VDP registers) and screen.png
# (sc2shot.py: what the VDP shows). The first port's harness: the MSX's
# message-line decoder and key driver are the harness phase's.
param(
    [string]$Machine  = 'C-BIOS_MSX1_BR',
    [string]$Rom      = (Join-Path $PSScriptRoot '..\..\..\nexthackmsx.rom'),
    [double]$Seconds  = 12,
    [string]$Keys     = '',
    [double]$After    = 3,
    [string]$Out      = (Join-Path $env:TEMP 'nexthack-openmsx\out'),
    [string]$OpenMSX  = 'F:\jogos\emuladores\MSX\openmsx\openmsx.exe',
    [string]$UserData = (Join-Path $env:TEMP 'nexthack-openmsx'),
    [int]$TimeoutSec  = 240
)
$ErrorActionPreference = 'Stop'
$share = Join-Path $UserData 'share'
New-Item -ItemType Directory -Force $share, $Out | Out-Null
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

Remove-Item -ErrorAction SilentlyContinue (Join-Path $Out '*')
$env:OPENMSX_HOME      = $UserData
$env:OPENMSX_USER_DATA = $share
$env:NH_OUT   = (Resolve-Path $Out).Path -replace '\\', '/'
$env:NH_SECS  = "$Seconds"
$env:NH_KEYS  = $Keys
$env:NH_AFTER = "$After"
$rom = (Resolve-Path $Rom).Path
$args = @('-machine', $Machine, '-carta', $rom, '-romtype', 'ASCII16',
          '-script', (Join-Path $PSScriptRoot 'openmsx.tcl'))
# On a desktop of its own: openMSX 21 opens its (ImGui) window even with
# renderer none, and -WindowStyle Hidden does not hide it (hiddendesk.ps1).
. (Join-Path $PSScriptRoot 'hiddendesk.ps1')
$p = Start-Hidden $OpenMSX $args
if (-not $p.WaitForExit($TimeoutSec * 1000)) {
    $p.Kill(); throw "openMSX did not finish in $TimeoutSec s"
}
$state = Join-Path $Out 'state.txt'
if (-not (Test-Path $state)) { throw "no dump (openMSX exit $($p.ExitCode)) -- is $Machine installed?" }
Get-Content $state
& python (Join-Path $PSScriptRoot 'sc2shot.py') (Join-Path $Out 'vram.bin') $state (Join-Path $Out 'screen.png')
