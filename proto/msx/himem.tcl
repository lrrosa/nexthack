# openMSX script: boot with no cartridge, let the disk ROM initialise and BASIC
# come up, then record HIMEM (0xFC4A) -- the top of RAM a program gets once
# the disk system has taken its work area -- and quit.
set outfile $::env(PROTO_OUT)
after time 12 {
    set f [open $outfile w]
    puts $f "himem=[expr {[peek 0xFC4A] | ([peek 0xFC4B] << 8)}]"
    puts $f "bottom=[expr {[peek 0xFC48] | ([peek 0xFC49] << 8)}]"
    close $f
    exit
}
