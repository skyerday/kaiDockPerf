// SPDX-License-Identifier: GPL-2.0-only
// From kaiHEN's attach module (GPL-2.0-only); DockPerf's module replaces it and keeps its work.
// The start of a module that rtld loads as a game's subsdk: the word at
// offset 4 locates MOD0, which tells rtld where the module's dynamic section,
// BSS and module object are. rtld relocates the module, binds its imports
// and runs its DT_INIT (dockperfHookInit); this entry is never called.

.section ".text.crt0", "ax"
.global __module_start
.hidden __module_start
__module_start:
    b .
    .word __nx_mod0 - __module_start

// MOD0 has the same fields as the SDK's own modules, as kaiHEN 1.0.0's attach module has: after the
// module object come three ranges, RELRO (empty here), the module's name and its build ID note,
// which the game's SDK reads when it walks the loaded modules, then zeros up to 64 bytes.
.section ".rodata.mod0", "a"
.align 2
__module_name:
    .word 0
    .word __module_name_end - __module_name_start
__module_name_start:
    .ascii "dockperf"
__module_name_end:
.align 2
__nx_mod0:
    .ascii "MOD0"
    .word __dynamic_start__ - __nx_mod0
    .word __bss_start__ - __nx_mod0
    .word __bss_end__ - __nx_mod0
    .word __eh_frame_hdr_start__ - __nx_mod0
    .word __eh_frame_hdr_end__ - __nx_mod0
    .word kaihenModuleObject - __nx_mod0
    .word 0
    .word 0
    .word __module_name - __nx_mod0
    .word __module_name_end - __nx_mod0
    .word __note_build_id_start__ - __nx_mod0
    .word __note_build_id_end__ - __nx_mod0
    .rept 10
    .word 0
    .endr
