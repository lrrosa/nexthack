# openMSX script for disk.rom: wait for r2[1] (done), dump r2[] labelled by
# the r2_names string the ROM itself carries, plus the SCREEN 1 name table,
# to $PROTO_OUT, quit. Polls every half emulated second.
set resaddr  $::env(PROTO_RES)
set nameaddr $::env(PROTO_NAMES)
set outfile  $::env(PROTO_OUT)
set polls 0

proc rd16 {a} { expr {[peek $a] | ([peek [expr {$a + 1}]] << 8)} }

proc dump {why} {
    global resaddr nameaddr outfile polls
    set names ""
    for {set a $nameaddr} {[peek $a] != 0} {incr a} { append names [format %c [peek $a]] }
    set f [open $outfile w]
    puts $f "why=$why"
    puts $f "polls=$polls"
    set i 0
    foreach n $names {
        set v [rd16 [expr {$resaddr + 2 * $i}]]
        puts $f [format "%s=%d (0x%04X)" $n $v $v]
        incr i
    }
    set blk [debug read_block VRAM 0x1800 768]
    binary scan $blk cu* cells
    for {set y 0} {$y < 24} {incr y} {
        set s ""
        for {set x 0} {$x < 32} {incr x} {
            set c [lindex $cells [expr {$y * 32 + $x}]]
            if {$c < 32 || $c > 126} { set c 32 }
            append s [format %c $c]
        }
        puts $f "screen|[string trimright $s]"
    }
    close $f
    exit
}

proc poll {} {
    global resaddr polls outfile
    incr polls
    # progress trail, for a run that never reaches done
    set lg [open "$outfile.log" a]
    puts $lg [format "poll=%d magic=%04X stage=%d pc=%04X sp=%04X A8=%02X" $polls \
        [rd16 $resaddr] [rd16 [expr {$resaddr + 48}]] [reg pc] [reg sp] [debug read ioports 0xA8]]
    close $lg
    if {[rd16 [expr {$resaddr + 2}]] == 1} { dump done; return }
    if {$polls > 600} { dump timeout; return }
    after time 0.5 poll
}

after time 0.5 poll
