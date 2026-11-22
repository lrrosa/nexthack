# openMSX script for openmsx.ps1: let the ROM run, type what we were given,
# then dump the machine to $NH_OUT and quit.
#   NH_OUT    folder for vram.bin, mem.bin (the CPU's view, 64 KB) and state.txt
#   NH_SECS   emulated seconds before the first key (and before the dump)
#   NH_KEYS   what to `type` after that, steps split on '|' (empty: none);
#             a step @row,mask presses that matrix position instead (the
#             same on every layout: @2,64 is A, @8,1 SPACE, @7,128 RETURN);
#             NH_AFTER emulated seconds pass after each step, then the dump
set out   $::env(NH_OUT)
set secs  $::env(NH_SECS)
set keys  $::env(NH_KEYS)
set after_secs $::env(NH_AFTER)

proc save_bin {path data} {
    set f [open $path wb]
    puts -nonewline $f $data
    close $f
}

proc dump {} {
    global out
    save_bin "$out/vram.bin" [debug read_block VRAM 0 16384]
    save_bin "$out/mem.bin"  [debug read_block memory 0 65536]
    set f [open "$out/state.txt" w]
    puts $f [format "pc=%04X" [reg pc]]
    puts $f [format "sp=%04X" [reg sp]]
    puts $f [format "a8=%02X" [debug read ioports 0xA8]]
    for {set r 0} {$r < 8} {incr r} { puts $f [format "vdp%d=%02X" $r [vdpreg $r]] }
    puts $f [format "time=%s" [machine_info time]]
    close $f
    exit
}

proc step {rest} {
    global after_secs
    if {[llength $rest] == 0} { dump; return }
    set k [lindex $rest 0]
    if {[regexp {^@(\d+),(\d+)$} $k -> row mask]} {
        # a matrix position, whatever the machine's layout: held 0.15 s
        keymatrixdown $row $mask
        after time 0.15 [list keymatrixup $row $mask]
    } else {
        type $k
    }
    after time $after_secs [list step [lrange $rest 1 end]]
}

proc go {} {
    global keys
    if {$keys eq ""} { dump } else { step [split $keys |] }
}

after time $secs go
