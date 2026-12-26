# === NextHack ZX Spectrum 128K build (branch zx128-port) ===
#   .\build-zx128.ps1            compile + link -> nexthack128.tap
#   .\build-zx128.ps1 -Clean     force a full rebuild
#   .\build-zx128.ps1 -CompileOnly   compile every module, report pass/fail (no link)
#
# Classic +zx target, 128K code-banking via port 0x7FFD (see memory
# zx128-banking-recipe): -clib=sdcc_iy (same codegen as the Next build), the
# vendored banked_call.asm trampoline, cold modules in BANK_N sections ORG'd by
# zpragma-zx128.inc. The 96 KB of Next Layer 2 images are dropped; title/victory
# become small SCRs (Phase 2). Objects go to obj-zx128/ with the .o suffix (zcc
# only recognises .o as a linkable object) so they never clash with the Next
# build's src/*.o.
#
# WHICH bank each module lands in comes from banks.json, passed to zcc as
# --codeseg/--constseg (the sources carry no #pragma codeseg -- see banks.ps1).
# Only banks 0/1/3/4/6/7 are pageable here, so this target is the tight one.
param([switch]$Clean, [switch]$CompileOnly)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
Set-Location $root

$env:ZCCCFG = (Join-Path $root '..\z88dk\lib\config\')
$env:PATH   = (Join-Path $root '..\z88dk\bin') + ';' + $env:PATH

$obj = Join-Path $root 'obj-zx128'
if (-not (Test-Path $obj)) { New-Item -ItemType Directory $obj | Out-Null }

# Source modules (drop the 8 Next Layer 2 image modules). banked_call.asm is the
# vendored 0x7FFD trampoline.
$csrcs = 'mainentry','nexthack','attract','nexthack_lvl','save','farlook','ascend','wizard','platform','platform_init','rng','level','levelgen','levelfov','monster','monster_ai','monster_spawn','secret','feature','throne','travel','trap','item','item_use','item_wear','sfx','music','leveltmpl','classes','spells','scr','title_scr','victory_scr'
$asrcs = 'banked_call','esxdetect','puttile_asm'
$cflags = @('+zx','-clib=sdcc_iy','-SO3','--max-allocs-per-node200000','-pragma-include:zpragma-zx128.inc')

# Bank assignment (banks.json -> --codeseg/--constseg). Validates that every
# module is declared and that the co-located groups share a bank, and throws
# before compiling if either is wrong. The .asm modules declare their own
# sections, so they are not in the manifest.
. (Join-Path $root 'banks.ps1')
$bank = Import-BankManifest -Target zx128 -Modules $csrcs

$sw = [Diagnostics.Stopwatch]::StartNew()
$fail = @()

# Incremental: a module is stale if its .o is missing, older than its .c, or
# older than ANY header / zpragma-zx128.inc (a shared-header change rebuilds all).
$depTime = (Get-ChildItem src/*.h, zpragma-zx128.inc, tools/txtpack.py | Measure-Object LastWriteTime -Maximum).Maximum
function Stale($src, $o) {
    if ($Clean -or -not (Test-Path $o)) { return $true }
    $ot = (Get-Item $o).LastWriteTime
    return (($ot -lt (Get-Item $src).LastWriteTime) -or ($ot -lt $depTime))
}

# The stale C modules compile in parallel, as build.ps1 does for the Next: a
# header edit recompiles all of them, which one at a time took ~28 minutes.
# The .seg stamp records the bank flags each .o was built with, so re-banking
# a module in banks.json recompiles exactly that module.
$todo = $csrcs | Where-Object {
    $seg = "obj-zx128/$_.seg"
    (-not (Test-Path $seg)) -or ((Get-Content $seg -Raw) -ne $bank[$_].Stamp) -or
    (Stale "src/$_.c" "obj-zx128/$_.o")
}
$csrcs | Where-Object { $_ -notin $todo } | ForEach-Object { "  --  $_.c (up to date)" }
if ($todo) {
    $zcccfg = $env:ZCCCFG; $zpath = $env:PATH
    $flags = @{}; $todo | ForEach-Object { $flags[$_] = $bank[$_].Flags }
    # The text dictionary (tools/txtpack.py, as build.ps1 does): each module
    # compiles from its packed copy in src/txt/zx128/ -- a folder of its own,
    # so the Next build can pack its copies at the same time. The 128K build
    # needs python anyway (mktap128.py), so there is no unpacked fallback.
    & python tools/txtpack.py encode-dir src/txt/zx128 $todo   # not @todo: one stale module is a string, which splats a char per arg
    if ($LASTEXITCODE -ne 0) { throw "Build aborted: tools/txtpack.py could not pack the text." }
    $results = $todo | ForEach-Object -ThrottleLimit 8 -Parallel {
        $env:ZCCCFG = $using:zcccfg
        $env:PATH   = $using:zpath
        $o = "obj-zx128/$_.o"
        $zargs = @($using:cflags) + ($using:flags)[$_] + @('--list', '-Isrc', '-c', "src/txt/zx128/$_.c", '-o', $o)
        $log = & zcc $zargs 2>&1
        [pscustomobject]@{ Mod = $_; Code = $LASTEXITCODE; Log = ($log -join "`n"); Ok = (Test-Path $o) }
    }
    # SDCC's own silent fault, looked for in what it just wrote (see build.ps1)
    $lis = @($results | Where-Object { $_.Code -eq 0 -and $_.Ok } | ForEach-Object { "src/txt/zx128/$($_.Mod).c.lis" })
    $wrong = @(if ($lis) { & python tools/cgcheck.py $lis })
    if ($lis -and $LASTEXITCODE -ne 0 -and -not $wrong) { throw "Build aborted: tools/cgcheck.py failed." }
    foreach ($r in $results) {
        $o = "obj-zx128/$($r.Mod).o"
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
        } else { Set-Content "obj-zx128/$($r.Mod).seg" $bank[$r.Mod].Stamp -NoNewline; "  ok  $($r.Mod).c" }
    }
}
foreach ($m in $asrcs) {
    $o = "obj-zx128/$m.o"
    if (Stale "src/$m.asm" $o) {
        $log = & zcc $cflags -c "src/$m.asm" -o $o 2>&1
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $o)) {
            $fail += [pscustomobject]@{ Mod = "$m.asm"; Log = ($log -join "`n") }
        } else { "  ok  $m.asm" }
    } else { "  --  $m.asm (up to date)" }
}

if ($fail) {
    "`n=== COMPILE FAILURES ($($fail.Count)) ==="
    $fail | ForEach-Object { "`n--- $($_.Mod) ---`n$($_.Log)" }
    throw "Build aborted: $($fail.Count) module(s) failed to compile."
}
if ($CompileOnly) { "`nAll modules compiled OK in {0:N1}s." -f $sw.Elapsed.TotalSeconds; return }

# --- link: the 128K tape ---
# We used to also link a .sna "for quick emulator testing", but it was never
# usable: appmake's snapshot does not carry the code-banked RAM banks, so it
# boots the resident title and crashes on the first banked call. It cost a link
# pass every build and was a standing trap (load the .tap, never the .sna), so
# it is no longer emitted.
# The runtime is the Next build's (see build.ps1): startup 31 is startup 1
# without the terminal drivers the game never used, and no stdio/malloc heaps.
$crt  = @('-startup=31', '-pragma-define:CLIB_STDIO_HEAP_SIZE=0', '-pragma-define:CLIB_MALLOC_HEAP_SIZE=0',
          '-pragma-define:CLIB_FOPEN_MAX=0', '-pragma-define:CLIB_OPEN_MAX=0')
$objs = ($csrcs + $asrcs) | ForEach-Object { "obj-zx128/$_.o" }
# Native commands do not throw under $ErrorActionPreference, and the .tap test
# below used to be the only check: a failed link left the last build's bank
# .bins, which mktap128.py then packed into a "new" tape, and a failed
# mktap128.py left the last .tap -- both ended in OK. So the old outputs go
# first, and every step's exit code is asked before the next one runs.
Remove-Item nexthack128.tap, nexthack128.map, nexthack128_*.bin -ErrorAction SilentlyContinue
"`nlinking nexthack128.tap ..."
& zcc +zx -vn -clib=sdcc_iy @crt -pragma-include:zpragma-zx128.inc -m $objs -o nexthack128 -create-app
if ($LASTEXITCODE -ne 0) { throw "LINK FAILED (zcc exited $LASTEXITCODE)." }
# appmake's tape holds only the resident CODE, not the extra banks; it is
# rebuilt with a 128K loader that pages + loads each bank, so it goes too.
Remove-Item nexthack128.tap -ErrorAction SilentlyContinue
"rebuilding nexthack128.tap with the bank-paging 128K loader ..."
& python tools/mktap128.py
if ($LASTEXITCODE -ne 0) { throw "TAPE FAILED (mktap128.py exited $LASTEXITCODE)." }
$sw.Stop()

if ((Test-Path nexthack128.tap) -and (Test-Path nexthack128.map)) {
    # mktap128.py already refuses a bank binary that outgrew its 16 KB window.
    # bankmap.py adds what nothing else checks: two Bank-5 tenants overlapping
    # (the grown fov_pool swallowed PREV_VIS for two releases). Silent when
    # clean -- the report only prints if something is wrong.
    $bm = & python tools/bankmap.py zx128 --check 2>&1
    if ($LASTEXITCODE -ne 0) {
        $bm
        throw "Build aborted: memory-map problem (see .claude/skills/bank-budget)."
    }
    $code = (Select-String -Path nexthack128.map -Pattern '__CODE_END_tail\s+=\s+\$([0-9A-Fa-f]+)').Matches[0].Groups[1].Value
    $bss  = (Select-String -Path nexthack128.map -Pattern '__BSS_END_tail\s+=\s+\$([0-9A-Fa-f]+)').Matches[0].Groups[1].Value
    "OK: nexthack128.tap built in {0:N1}s.  resident __CODE_END=`${1}  __BSS_END=`${2}" -f $sw.Elapsed.TotalSeconds, $code, $bss
} else {
    throw "LINK FAILED: no nexthack128.tap/.map was written."
}
