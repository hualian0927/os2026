.section .rodata
.globl _binary_obj___user_hello_out_start
_binary_obj___user_hello_out_start:
.incbin "/home/lhl/os2026-lab5/code/obj/__user_hello.out"
.globl _binary_obj___user_hello_out_size
.set _binary_obj___user_hello_out_size, .-_binary_obj___user_hello_out_start
