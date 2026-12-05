/* elftest.c - the test program for the ELF loader: freestanding, no libc.
 * It only talks to the kernel through int 0x80 (write, sleep, exit).
 * Linked at ELF_PROG_START (0x800000) by tools/elftest.ld and embedded
 * into the kernel image by src/elftest_blob.S. */
#include <stdint.h>

#define SYS_EXIT  0
#define SYS_WRITE 1
#define SYS_SLEEP 2

static uint32_t syscall3(uint32_t num, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "b"(a), "c"(b), "d"(c)
                     : "memory");
    return ret;
}

static void write_str(const char *s) {
    uint32_t len = 0;
    while (s[len]) len++;
    syscall3(SYS_WRITE, 1, (uint32_t)s, len);
}

void _start(void) {
    write_str("hello from ELF\n");
    syscall3(SYS_SLEEP, 200, 0, 0);
    write_str("ELF slept 200ms, exiting\n");
    syscall3(SYS_EXIT, 0, 0, 0);
    for (;;) __asm__ volatile("hlt");
}
