# openMSX script: wait for the prototype's `res.done`, dump `res` and the
# SCREEN 1 name table to $PROTO_OUT, quit. Polls every half emulated second.
set resaddr $::env(PROTO_RES)
set outfile $::env(PROTO_OUT)
set polls 0
set jiffy_prev -1
set hz 0

proc rd16 {a} { expr {[peek $a] | ([peek [expr {$a + 1}]] << 8)} }
proc rd32 {a} { expr {[rd16 $a] | ([rd16 [expr {$a + 2}]] << 16)} }

proc dump {why} {
    global resaddr outfile polls hz
    set r $resaddr
    set f [open $outfile w]
    puts $f "why=$why"
    puts $f "polls=$polls"
    puts $f "jiffy_hz=$hz"
    set magic ""
    for {set i 0} {$i < 5} {incr i} { append magic [format %c [peek [expr {$r + $i}]]] }
    puts $f "magic=$magic"
    set names {done sig_ok add_ok big_ok chain_ok data_ok bss_ok bank_ok ticks_seen bank_at_start bank_at_end}
    set off 6
    foreach n $names { puts $f "$n=[peek [expr {$r + $off}]]"; incr off }
    foreach n {stress_loops stress_errors t_resident t_banked himem sp_at_main} {
        puts $f "$n=[rd16 [expr {$r + $off}]]"; incr off 2
    }
    foreach n {chain_got chain_want} { puts $f "$n=[rd32 [expr {$r + $off}]]"; incr off 4 }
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
    global resaddr polls jiffy_prev hz
    incr polls
    set j [rd16 0xFC9E]
    if {$jiffy_prev >= 0} { set hz [expr {(($j - $jiffy_prev) & 0xFFFF) * 2}] }
    set jiffy_prev $j
    if {[peek [expr {$resaddr + 6}]] == 1} { dump done; return }
    if {$polls > 600} { dump timeout; return }
    after time 0.5 poll
}

after time 0.5 poll
