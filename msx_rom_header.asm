; MSX MegaROM header for NextHack (build-msx.ps1). z88dk's rom.asm includes
; this file, from the directory the link runs in, when the link passes
; -pragma-define:CRT_MSX_CUSTOM_HEADER=1 -- so it lives at the repo root, beside
; mmap.inc and the zpragma files. Proven in proto/msx (disk.rom).
;
; The BIOS calls each cartridge's INIT during its slot scan. Starting the game
; from INIT means a disk ROM in a later slot never initialises (no BDOS, so no
; save), which is what proto.rom does. Instead INIT only hooks H.STKE (0xFEDA),
; which BASIC calls once every ROM, the disk ROM included, has run its INIT;
; the hook is an inter-slot call (RST 30h, CALLF) back into page 1 of this
; cartridge, at the CRT's `start`. The game's own boot (platform_msx.c)
; writes RET back over H.STKE once it is running, so the hook fires once.

    defm    "AB"
    defw    defer_init
    defw    0               ; CALL statement handler
    defw    0               ; device handler
    defw    0               ; BASIC text
    defs    6

defer_init:
    call    $0138           ; RSLREG: A = primary slot register
    rrca
    rrca
    and     $03             ; primary slot of page 1 = this cartridge
    ld      c,a
    ld      b,0
    ld      hl,$FCC1        ; EXPTBL: bit 7 = slot expanded
    add     hl,bc
    ld      a,(hl)
    and     $80
    or      c
    ld      c,a
    inc     hl
    inc     hl
    inc     hl
    inc     hl              ; SLTTBL: mirror of that slot's secondary register
    ld      a,(hl)
    and     $0C             ; secondary slot of page 1
    or      c               ; A = slot ID, F000SSPP
    ld      ($FEDB),a
    ld      hl,start
    ld      ($FEDC),hl
    ld      a,$C9           ; RET
    ld      ($FEDE),a
    ld      a,$F7           ; RST 30h, written last: the hook is live only
    ld      ($FEDA),a       ; once its slot and address are in place
    ret
