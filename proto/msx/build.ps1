# MSX MegaROM prototypes: resident bank 0 + three 16 KB banks behind an
# ASCII16 mapper. Bank assignment mirrors banks.json: --codeseg/--constseg on
# the command line, nothing in the sources.
#   proto.rom  starts from INIT (no disk ROM): banking + stress + timing
#   disk.rom   starts after the disk ROM (H.STKE, msx_rom_header.asm):
#              page-0 RAM with our own ISR + a 16 KB save/load through BDOS
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$z88  = Join-Path $here '..\..\..\z88dk'
$env:ZCCCFG = Join-Path $z88 'lib\config\'
$env:PATH   = (Join-Path $z88 'bin') + ';' + $env:PATH
Push-Location $here
try {
    Remove-Item -ErrorAction SilentlyContinue *.o, *.rom, *.bin, *.map, *.lis
    $common = @('+msx', '-subtype=rom', '-compiler=sdcc', '-SO3',
                '-pragma-define:MAPPER_ASCII16=1')
    $units = [ordered]@{
        main   = @()
        disk   = @()
        common = @()
        bank1  = @('--codeseg', 'CODE_1', '--constseg', 'RODATA_1')
        bank2  = @('--codeseg', 'CODE_2', '--constseg', 'RODATA_2')
        bank3  = @('--codeseg', 'CODE_3', '--constseg', 'RODATA_3')
    }
    foreach ($u in $units.Keys) {
        $log = & zcc @common @($units[$u]) -c "$u.c" -o "$u.o" 2>&1
        if ($LASTEXITCODE -ne 0) { $log; throw "compile $u failed" }
        # warning 158 is bank1's 4 KB table literal: the bytes are right
        $log | Where-Object { $_ -notmatch 'EVELYN|warning 158' }
    }
    $banks = @('common.o', 'bank1.o', 'bank2.o', 'bank3.o')
    "--- proto.rom"
    & zcc @common -m main.o @banks -o proto -create-app 2>&1
    if ($LASTEXITCODE -ne 0) { throw 'link proto failed' }
    "--- disk.rom"
    & zcc @common '-pragma-define:CRT_MSX_CUSTOM_HEADER=1' -m disk.o @banks `
        -o disk -create-app 2>&1
    if ($LASTEXITCODE -ne 0) { throw 'link disk failed' }
    Get-ChildItem *.rom | ForEach-Object { '{0,-10} {1,6} B' -f $_.Name, $_.Length }
} finally { Pop-Location }
