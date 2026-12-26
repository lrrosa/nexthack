# === NextHack MSX build (MSX1, 64 KB RAM, ASCII16 MegaROM) ===
#   .\build-msx.ps1               compile + link -> nexthackmsx.rom
#   .\build-msx.ps1 -Clean        force a full rebuild
#   .\build-msx.ps1 -CompileOnly  compile every module, report pass/fail (no link)
#
# Classic +msx target, -subtype=rom with the ASCII16 mapper: bank 0 of the
# cartridge is the resident half, fixed at 0x4000-0x7FFF, and banks 1.. page in
# at 0x8000-0xBFFF through z88dk's own banked_call (rom.asm), which writes the
# mapper at 0x7000. RAM is not banked: BSS and DATA sit in page 3 from 0xC000,
# the stack under HIMEM, and the 128K's Bank-5 buffers in page 0, which the
# game switches to RAM itself (platform_msx.c, src/memmap.h). The game logic is
# the 128K's -- every #else of an #ifdef __ZXNEXT -- so only the platform layer
# is the MSX's own. Proven piece by piece in proto/msx first.
#
# WHICH bank each module lands in comes from banks.json (its "msx" section), as
# for the other two targets. The cartridge starts after the disk ROM
# (msx_rom_header.asm, at the repo root because rom.asm includes it from the
# link's directory), so a machine with a drive keeps its BDOS for the save.
param([switch]$Clean, [switch]$CompileOnly)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
Set-Location $root

$env:ZCCCFG = (Join-Path $root '..\z88dk\lib\config\')
$env:PATH   = (Join-Path $root '..\z88dk\bin') + ';' + $env:PATH

$obj = Join-Path $root 'obj-msx'
if (-not (Test-Path $obj)) { New-Item -ItemType Directory $obj | Out-Null }

# The 128K's modules, with the MSX's platform layer and SCREEN 2 images in
# place of its ULA blits and SCRs. No .asm: the trampoline is the CRT's.
$csrcs = 'mainentry','nexthack','attract','nexthack_lvl','save','farlook','ascend','wizard','platform','platform_msx','keyboard_msx','platform_init','rng','level','levelgen','levelfov','monster','monster_ai','monster_spawn','secret','feature','throne','travel','trap','item','item_use','item_wear','sfx','music','leveltmpl','classes','spells','title_sc2','victory_sc2'
$cflags = @('+msx','-subtype=rom','-compiler=sdcc','-SO3','--max-allocs-per-node200000')

. (Join-Path $root 'banks.ps1')
$bank = Import-BankManifest -Target msx -Modules $csrcs

$sw = [Diagnostics.Stopwatch]::StartNew()
$fail = @()

# Incremental, as build-zx128.ps1: stale if the .o is missing, older than its
# .c, or older than any header (a shared-header change rebuilds all).
$depTime = (Get-ChildItem src/*.h, tools/txtpack.py | Measure-Object LastWriteTime -Maximum).Maximum
function Stale($src, $o) {
    if ($Clean -or -not (Test-Path $o)) { return $true }
    $ot = (Get-Item $o).LastWriteTime
    return (($ot -lt (Get-Item $src).LastWriteTime) -or ($ot -lt $depTime))
}

$todo = $csrcs | Where-Object {
    $seg = "obj-msx/$_.seg"
    (-not (Test-Path $seg)) -or ((Get-Content $seg -Raw) -ne $bank[$_].Stamp) -or
    (Stale "src/$_.c" "obj-msx/$_.o")
}
$csrcs | Where-Object { $_ -notin $todo } | ForEach-Object { "  --  $_.c (up to date)" }
if ($todo) {
    $zcccfg = $env:ZCCCFG; $zpath = $env:PATH
    $flags = @{}; $todo | ForEach-Object { $flags[$_] = $bank[$_].Flags }
    # The text dictionary (tools/txtpack.py): each module compiles from its
    # packed copy in src/txt/msx/, a folder of its own so the three builds can
    # pack at the same time.
    & python tools/txtpack.py encode-dir src/txt/msx $todo   # not @todo (see build-zx128.ps1)
    if ($LASTEXITCODE -ne 0) { throw "Build aborted: tools/txtpack.py could not pack the text." }
    $results = $todo | ForEach-Object -ThrottleLimit 8 -Parallel {
        $env:ZCCCFG = $using:zcccfg
        $env:PATH   = $using:zpath
        $o = "obj-msx/$_.o"
        $zargs = @($using:cflags) + ($using:flags)[$_] + @('--list', '-Isrc', '-c', "src/txt/msx/$_.c", '-o', $o)
        $log = & zcc $zargs 2>&1
        [pscustomobject]@{ Mod = $_; Code = $LASTEXITCODE; Log = ($log -join "`n"); Ok = (Test-Path $o) }
    }
    # SDCC's own silent fault, looked for in what it just wrote (see build.ps1)
    $lis = @($results | Where-Object { $_.Code -eq 0 -and $_.Ok } | ForEach-Object { "src/txt/msx/$($_.Mod).c.lis" })
    $wrong = @(if ($lis) { & python tools/cgcheck.py $lis })
    if ($lis -and $LASTEXITCODE -ne 0 -and -not $wrong) { throw "Build aborted: tools/cgcheck.py failed." }
    foreach ($r in $results) {
        $o = "obj-msx/$($r.Mod).o"
        $w = @($wrong | Where-Object { $_ -like "$($r.Mod): *" })
        if ($r.Code -ne 0 -or -not $r.Ok) {
            $fail += [pscustomobject]@{ Mod = "$($r.Mod).c"; Log = $r.Log }
        } elseif ($w) {
            Remove-Item $o -ErrorAction SilentlyContinue
            $fail += [pscustomobject]@{ Mod = "$($r.Mod).c"; Log = "the compiler wrote wrong code (tools/cgcheck.py says how to write the C):`n" + ($w -join "`n") }
        } elseif ($r.Log -match '2147483647') {
            # z80asm clamped a literal: miscompiled (see build.ps1, CLAUDE.md)
            Remove-Item $o -ErrorAction SilentlyContinue
            $fail += [pscustomobject]@{ Mod = "$($r.Mod).c"; Log = "z80asm clamped a literal to 2147483647 (see CLAUDE.md, Gotchas):`n" + $r.Log }
        } else { Set-Content "obj-msx/$($r.Mod).seg" $bank[$r.Mod].Stamp -NoNewline; "  ok  $($r.Mod).c" }
    }
}

if ($fail) {
    "`n=== COMPILE FAILURES ($($fail.Count)) ==="
    $fail | ForEach-Object { "`n--- $($_.Mod) ---`n$($_.Log)" }
    throw "Build aborted: $($fail.Count) module(s) failed to compile."
}
if ($CompileOnly) { "`nAll modules compiled OK in {0:N1}s." -f $sw.Elapsed.TotalSeconds; return }

# --- link: the MegaROM ---
# CLIB_DEFAULT_SCREEN_MODE=-1 keeps the CRT from setting a screen mode of its
# own (platform_msx.c sets SCREEN 2 itself); no stdio, no heaps, as on the
# other two targets. The banked-call stack holds 4 bytes a nested __banked
# call, and our interrupt handler's few pushes land on it when a frame
# interrupt comes inside the trampoline.
$crt = @('-pragma-define:MAPPER_ASCII16=1', '-pragma-define:CRT_MSX_CUSTOM_HEADER=1',
         '-pragma-define:CLIB_DEFAULT_SCREEN_MODE=-1', '-pragma-define:CRT_ENABLE_STDIO=0',
         '-pragma-define:CLIB_MALLOC_HEAP_SIZE=0', '-pragma-define:CLIB_STDIO_HEAP_SIZE=0',
         '-pragma-define:CLIB_BANKING_STACK_SIZE=128')
$objs = $csrcs | ForEach-Object { "obj-msx/$_.o" }
Remove-Item nexthackmsx.rom, nexthackmsx.map, nexthackmsx_*.bin -ErrorAction SilentlyContinue
"`nlinking nexthackmsx.rom ..."
& zcc +msx -subtype=rom -compiler=sdcc @crt -m $objs -o nexthackmsx -create-app
if ($LASTEXITCODE -ne 0) { throw "LINK FAILED (zcc exited $LASTEXITCODE)." }
$sw.Stop()
if (-not ((Test-Path nexthackmsx.rom) -and (Test-Path nexthackmsx.map))) {
    throw "LINK FAILED: no nexthackmsx.rom/.map was written."
}

# --- the three limits nothing else checks on this target ---
function Get-MapSym([string]$name) {
    $m = Select-String -Path nexthackmsx.map -Pattern ('^' + [regex]::Escape($name) + '\s+= \$([0-9A-Fa-f]+)') |
         Select-Object -First 1
    if (-not $m) { throw "nexthackmsx.map has no $name" }
    [Convert]::ToInt32($m.Matches[0].Groups[1].Value, 16)
}
# 1. The resident half is ROM bank 0, 0x4000-0x7FFF: its code, its consts and
#    the initial values the CRT copies into DATA must all end below 0x8000,
#    where the bank window begins.
#    The initial values follow the consts (__ROMABLE_END), DATA's size.
$resEnd = (Get-MapSym '__ROMABLE_END_tail') + (Get-MapSym '__DATA_END_tail') - (Get-MapSym '__DATA_head')
# 2. Every banked page fits its 16 KB window.
$over = Get-ChildItem nexthackmsx_BANK_*.bin | Where-Object { $_.Length -gt 16384 }
# 3. BSS and DATA from 0xC000 must leave the stack room under HIMEM, which a
#    disk ROM pulls down to 0xDE77 (the lowest measured, proto/msx): 512 B
#    of stack, as the Spectrum keeps.
$bssEnd = Get-MapSym '__BSS_END_tail'
$ramTop = 0xDE77 - 512
$bad = @()
if ($resEnd -gt 0x8000) { $bad += ('resident ROM ends at 0x{0:X4}, past 0x8000' -f $resEnd) }
foreach ($b in $over) { $bad += "$($b.Name) is $($b.Length) B, over 16384" }
if ($bssEnd -gt $ramTop) { $bad += ('RAM (BSS+DATA) ends at 0x{0:X4}, past 0x{1:X4} (HIMEM 0xDE77 less 512 B of stack)' -f $bssEnd, $ramTop) }
if ($bad) { throw ("Build aborted: the MSX memory map does not fit.`n  " + ($bad -join "`n  ")) }

"OK: nexthackmsx.rom ({0} KB) built in {1:N1}s.  resident ROM ends `${2:X4} ({3} B free), RAM `${4:X4} ({5} B to the stack reserve)" -f `
    ((Get-Item nexthackmsx.rom).Length / 1024), $sw.Elapsed.TotalSeconds, $resEnd, (0x8000 - $resEnd), $bssEnd, ($ramTop - $bssEnd)
