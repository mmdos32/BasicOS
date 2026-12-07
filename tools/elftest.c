/* elftest.c - the test program for the ELF loader: freestanding, no libc.
 * It only talks to the kernel through int 0x80 (write, sleep, exit).
 * Linked at ELF_PROG_START (0x800000) by tools/elftest.ld and embedded
 * into the kernel image by src/elftest_blob.S.
 *
 * It reads argc/argv off its initial stack (esp points at argc, then the
 * argv pointers, then NULL) and prints them, so it doubles as the test
 * for argv support: `exec elftest one two` prints argc=3 and the args. */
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

static void write_uint(uint32_t n) {
    char buf[11];
    int i = 10;
    buf[i] = 0;
    if (n == 0) { write_str("0"); return; }
    while (n) { buf[--i] = (char)('0' + (n % 10)); n /= 10; }
    write_str(buf + i);
}

/* _start is naked: it saves the entry stack pointer first, because a C
 * prologue would move esp before elf_main could read argc/argv off it. */
__attribute__((naked)) void _start(void) {
    __asm__ volatile(
        "mov %esp, %eax\n\t"
        "push %eax\n\t"
        "call elf_main\n\t"
        "1: hlt\n\t"
        "jmp 1b\n\t");
}

void elf_main(uint32_t *stack) {
    int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    write_str("argc=");
    write_uint((uint32_t)argc);
    write_str("\n");
    for (int i = 0; i < argc; i++) {
        write_str("argv[");
        write_uint((uint32_t)i);
        write_str("]=");
        write_str(argv[i]);
        write_str("\n");
    }
    write_str("hello from ELF\n");
    syscall3(SYS_SLEEP, 200, 0, 0);
    write_str("ELF slept 200ms, exiting\n");
    syscall3(SYS_EXIT, 0, 0, 0);
    for (;;) __asm__ volatile("hlt");
}
