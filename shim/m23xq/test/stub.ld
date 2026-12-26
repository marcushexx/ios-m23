ENTRY(_start)
SECTIONS { . = 0x47000000; .text : { *(.text*) } /DISCARD/ : { *(.comment) *(.note*) } }
