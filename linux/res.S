/* res.S - data the Windows build keeps as resources in the .exe (res/retrowrite.rc) */
    .section .rodata
    .global rw_res2_start
    .global rw_res2_end
    .balign 16
rw_res2_start:
    .incbin "res/thesaurus.bin"
rw_res2_end:
    .byte 0
    .global rw_icon_start
    .global rw_icon_end
    .balign 16
rw_icon_start:
    .incbin "res/icon64.png"
rw_icon_end:
    .byte 0
    .section .note.GNU-stack,"",@progbits
