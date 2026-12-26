# === NextHack incremental + parallel build (banked; nightly z88dk) ===
#   .\build.ps1           build nexthack.nex, recompiling only changed modules
#   .\build.ps1 -Clean    force a full rebuild of every module
#
# The game is code-banked (>64K): hot code + all data resident in 0x8000-0xBFF0,
# cold code banked into PAGE_20/22/26/28 (the 0xC000 window). That needs the
# nightly z88dk (__banked trampoline) + the banking pragmas (zpragma.inc, and
# mmap.inc auto-appended via CRT_APPEND_MMAP). Each .c compiles separately to a
# .o (banking sections preserved), so we skip untouched modules and compile the
# stale ones in parallel; the link applies the banking pragmas + mmap.
#
# WHICH bank each module lands in comes from banks.json, passed to zcc as
# --codeseg/--constseg (the sources carry no #pragma codeseg -- see banks.ps1).
# Moving a module is one edit there, and only that module recompiles.
# build.bat is the simple fallback (it forwards the full build here).
param([switch]$Clean)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
Set-Location $root

$env:ZCCCFG = (Join-Path $root '..\z88dk\lib\config\')
$env:PATH   = (Join-Path $root '..\z88dk\bin') + ';' + $env:PATH
$zcccfg = $env:ZCCCFG   # captured for the parallel runspaces ($using:)
$zpath  = $env:PATH

$srcs   = 'mainentry','nexthack','attract','nexthack_lvl','save','farlook','ascend','wizard','platform','platform_init','rng','level','levelgen','levelfov','monster','monster_ai','monster_spawn','secret','feature','throne','travel','trap','item','item_use','item_wear','sfx','music','leveltmpl','classes','spells','titlegfx0','titlegfx1','titlegfx2','titlepal','victorygfx0','victorygfx1','victorygfx2','victorypal'
$cflags = @('+zxn','-clib=sdcc_iy','-SO3','--max-allocs-per-node200000','-pragma-include:zpragma.inc')

# Bank assignment (banks.json -> --codeseg/--constseg). This also validates that
# every module is declared and that the co-located groups share a bank, and it
# throws before a single module is compiled if either is wrong.
. (Join-Path $root 'banks.ps1')
$bank = Import-BankManifest -Target next -Modules $srcs
$bankFlags = @{}; $srcs | ForEach-Object { $bankFlags[$_] = $bank[$_].Flags }

# Coarse but safe dependency rule: a module is stale if its .o is missing,
# older than its own .c, or older than ANY header (a game.h/platform.h change
# touches many modules, so rebuild them all) or zpragma.inc/mmap.inc. Most edits
# are to one .c -> only that module recompiles.
# The .seg stamp next to the .o records the bank flags it was built with, so
# re-banking a module in banks.json rebuilds exactly that module.
$depTime = (Get-ChildItem src/*.h, zpragma.inc, mmap.inc, tools/txtpack.py | Measure-Object LastWriteTime -Maximum).Maximum
$todo = $srcs | Where-Object {
    $o = "src/$_.o"; $seg = "src/$_.seg"
    $Clean -or
    -not (Test-Path $o) -or
    -not (Test-Path $seg) -or
    ((Get-Content $seg -Raw) -ne $bank[$_].Stamp) -or
    ((Get-Item $o).LastWriteTime -lt (Get-Item "src/$_.c").LastWriteTime) -or
    ((Get-Item $o).LastWriteTime -lt $depTime)
}

$sw = [Diagnostics.Stopwatch]::StartNew()

if ($todo) {
    "Compiling ($($todo.Count)): $($todo -join ', ')"
    # The text dictionary (tools/txtpack.py): each module compiles from its
    # packed copy in src/txt/next/, whose message literals are shorter and
    # whose lines are where src/<mod>.c has them. -Isrc finds the headers from
    # there. Without python the plain sources compile instead -- print_str
    # draws plain text as ever, so the game is the same, only the banks fuller.
    $cdir = 'src'
    $list = @()
    if (Get-Command python -ErrorAction SilentlyContinue) {
        & python tools/txtpack.py encode-dir src/txt/next $todo   # not @todo: one stale module is a string, which splats a char per arg
        if ($LASTEXITCODE -ne 0) { throw "Build aborted: tools/txtpack.py could not pack the text." }
        $cdir = 'src/txt/next'
        $list = @('--list')       # beside each copy, for tools/cgcheck.py below
    } else {
        "NOTE: python not found -- compiling the unpacked text (the banks fill faster)."
    }
    $results = $todo | ForEach-Object -ThrottleLimit 8 -Parallel {
        $env:ZCCCFG = $using:zcccfg
        $env:PATH   = $using:zpath
        $zargs = @($using:cflags) + ($using:bankFlags)[$_] + $using:list + @('-Isrc', '-c', "$($using:cdir)/$_.c", '-o', "src/$_.o")
        $log = & zcc $zargs 2>&1
        [pscustomobject]@{ Mod = $_; Code = $LASTEXITCODE; Log = ($log -join "`n") }
    }
    # z80asm clamps a hex literal above 0x7FFFFFFF to 2147483647, and SDCC can
    # write a NEGATIVE constant offset as one (`+((0xffffffaf) & 0xFF)`): the
    # BFS flood's `p[-81]` assembled as p[-1], with one warning as the only
    # sign (2026-09-27). Such a module is miscompiled -- treat it as failed,
    # and drop its .o so a later build cannot quietly link it.
    $results | Where-Object { $_.Code -eq 0 -and $_.Log -match '2147483647' } | ForEach-Object {
        $_.Code = 1
        $_.Log = "z80asm clamped a literal to 2147483647 (see CLAUDE.md, Gotchas):`n" + $_.Log
        Remove-Item "src/$($_.Mod).o" -ErrorAction SilentlyContinue
    }
    # And SDCC itself miscompiles one shape of C without a word: an equality test
    # of a byte against a global one. tools/cgcheck.py finds what it wrote.
    if ($list) {
        $lis = @($results | Where-Object { $_.Code -eq 0 } | ForEach-Object { "$cdir/$($_.Mod).c.lis" })
        if ($lis) {
            $wrong = @(& python tools/cgcheck.py $lis)
            if ($LASTEXITCODE -ne 0 -and -not $wrong) { throw "Build aborted: tools/cgcheck.py failed." }
            foreach ($r in $results) {
                $w = @($wrong | Where-Object { $_ -like "$($r.Mod): *" })
                if (-not $w) { continue }
                $r.Code = 1
                $r.Log = "the compiler wrote wrong code (tools/cgcheck.py says how to write the C):`n" + ($w -join "`n")
                Remove-Item "src/$($r.Mod).o" -ErrorAction SilentlyContinue
            }
        }
    }
    $failed = $results | Where-Object { $_.Code -ne 0 -or -not (Test-Path "src/$($_.Mod).o") }
    # Stamp only what actually built, so a failed module stays stale next time.
    $results | Where-Object { $_ -notin $failed } |
        ForEach-Object { Set-Content "src/$($_.Mod).seg" $bank[$_.Mod].Stamp -NoNewline }
    if ($failed) {
        $failed | ForEach-Object { "COMPILE FAILED: src/$($_.Mod).c`n$($_.Log)" }
        throw "Build aborted: $($failed.Count) module(s) failed to compile."
    }
} else {
    "All objects up to date."
}

# Link stage: combine the .o files into the .nex (+ .map), applying the banking
# pragmas (REGISTER_SP/CRT_APPEND_MMAP/CLIB_BANKING_SEGMENT) and the page mmap.
# $crt is the C runtime the game actually uses, and nothing more: startup 31 is
# startup 1 without its stdin/stdout terminal drivers, which the game never
# called (it draws its own tilemap and reads keys through in_inkey), and the
# zero sizes drop the stdio and malloc heaps (file I/O is esx_f_* direct, and
# nothing allocates). That was 3.6 KB of the resident half. Kept here rather
# than in zpragma.inc because they only touch the link: an edit to that file
# recompiles every module.
$crt  = @('-startup=31', '-pragma-define:CLIB_STDIO_HEAP_SIZE=0', '-pragma-define:CLIB_MALLOC_HEAP_SIZE=0',
          '-pragma-define:CLIB_FOPEN_MAX=0', '-pragma-define:CLIB_OPEN_MAX=0')
$objs = $srcs | ForEach-Object { "src/$_.o" }
# A native command's failure does not throw under $ErrorActionPreference, and
# the checks below used to ask only whether nexthack.nex EXISTED: a failed
# link left the last build's .nex, .map and page .bins in place and printed OK
# over them. So the old outputs go first -- a stale page .bin also fed the
# overflow guard and bankmap.py long after its page was gone (PAGE_24 sat
# there from June) -- and zcc's own exit code is asked as well.
Remove-Item nexthack.nex, nexthack.map, nexthack_*.bin -ErrorAction SilentlyContinue
& zcc +zxn -subtype=nex -vn -clib=sdcc_iy @crt -pragma-include:zpragma.inc -m $objs -o nexthack -create-app
$link = $LASTEXITCODE
$sw.Stop()
if ($link -ne 0) { throw "LINK FAILED (zcc exited $link)." }

if ((Test-Path nexthack.nex) -and (Test-Path nexthack.map)) {
    # A banked page section can silently overflow its 16 KB window: the linker
    # emits it anyway and the tail is lost when the bank is loaded (the 128K
    # shipped a template-level crash exactly this way). Refuse oversized pages.
    $fat = Get-ChildItem "nexthack_PAGE_*.bin" -ErrorAction SilentlyContinue |
           Where-Object { $_.Length -gt 16384 }
    if ($fat) {
        $fat | ForEach-Object { "PAGE OVERFLOW: $($_.Name) is $($_.Length) bytes (16384 max)" }
        throw "Build aborted: a banked page overflowed its 16 KB window."
    }
    # The guard above only sees a bank that outgrew its window. bankmap.py also
    # catches what nothing else does: two Bank-5 tenants overlapping (a grown
    # fov_pool swallowed PREV_VIS for two releases) and the Layer 2 palettes
    # spilling out of bank 11 (scrambles the title, invisible to ZRCP). Silent
    # when clean; the report only prints if something is wrong.
    # Python is optional here (the Next build otherwise needs none) -- if it is
    # missing we warn rather than block the build.
    if (Get-Command python -ErrorAction SilentlyContinue) {
        $bm = & python tools/bankmap.py next --check 2>&1
        if ($LASTEXITCODE -ne 0) {
            $bm
            throw "Build aborted: memory-map problem (see .claude/skills/bank-budget)."
        }
    } else {
        "NOTE: python not found -- skipped the bankmap memory-map check."
    }
    $code = (Select-String -Path nexthack.map -Pattern '__CODE_END_tail\s+=\s+\$([0-9A-Fa-f]+)').Matches[0].Groups[1].Value
    $bss  = (Select-String -Path nexthack.map -Pattern '__BSS_END_tail\s+=\s+\$([0-9A-Fa-f]+)').Matches[0].Groups[1].Value
    "OK: nexthack.nex built in {0:N1}s.  resident __CODE_END=`${1}  __BSS_END=`${2}" -f $sw.Elapsed.TotalSeconds, $code, $bss
} else {
    throw "LINK FAILED: no nexthack.nex/.map was written."
}
