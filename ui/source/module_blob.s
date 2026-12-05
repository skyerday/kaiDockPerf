// The in-game module the frontend installs: ../hook/build/subsdk, found through the assembler's
// include path (-Wa,-I in the Makefile). main.c reads its build ID at offset 0x40.
.section .rodata.dockperf_module, "a"
.balign 16
.global dockperf_module_start
.global dockperf_module_end
dockperf_module_start:
    .incbin "subsdk"
dockperf_module_end:
