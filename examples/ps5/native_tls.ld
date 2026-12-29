/* SPDX-License-Identifier: Apache-2.0
   Not a whole linker script: the two changes that make native thread-local storage work in a title (docs/08-platform.md 8.1). Put them into the script your base project links with.

   Why: the payload SDK's wrapper emulates thread-local variables, a function call for each access. With -ftls-model=local-exec an access is one instruction (fs:offset). In a renderer that
   asks "which thread am I" many times a draw this is worth it. */

PHDRS {
    /* ... yours, as before ... */
    tls PT_TLS FLAGS (0x4);              /* 1. lld refuses thread-local symbols without this header */
}
SECTIONS {
    /* ... yours, as before, up to .data. "data" below is the name of the segment .data goes into ... */

    /* 2. BEFORE .data: the converter stores the data segment up to the end of its last section with values other than thread-local ones. Behind .data, the variables' first values were left out and
          came up as zeros: threads that start with garbage. */
    .tdata : ALIGN(32) { *(.tdata .tdata.* .gnu.linkonce.td.*) } : data : tls
    .tbss  : ALIGN(32) { *(.tbss .tbss.* .gnu.linkonce.tb.*) }   : data : tls
    /* not more than 32: the console's loader refuses the title otherwise ("alignment of segment ... must be less than 32"). tools/build/elf_report.py checks it */

    /* ... then .data, .bss and the rest, as before. The first of them must name its segment (": data") again: a section without one goes where the section before it went, here into the TLS segment, too ... */
}

/* At the start of the title, check it once: a second thread must see the first values, and its own copy.
       static __thread int probe = 0x1234;   main: probe = 1;   thread: assert(probe == 0x1234)
   Every guest thread carries the whole block. Keep it small (34 KB in the reference port; it was 200): large per-thread tables are allocated at first use, a pointer is thread-local. */
