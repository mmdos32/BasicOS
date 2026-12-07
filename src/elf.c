/* elf.c - a small ELF32 loader: parse an ET_EXEC/EM_386 image from RAM,
 * copy its PT_LOAD segments into the user program region and run it.
 * No relocations, no dynamic linking: v0.17 loads static executables only.
 * Programs start with argc/argv on their initial stack (see elf_run).
 */
#include <stdint.h>

#include "elf.h"
#include "fs.h"
#include "io.h"
#include "klib.h"
#include "sched.h"
#include "syscall.h"
#include "vga.h"

/* ---------------------------------------------------------------- ELF32 */
#define EI_NIDENT 16
#define ELFCLASS32 1
#define ELFDATA2LSB 1
#define ET_EXEC 2
#define EM_386 3
#define PT_LOAD 1

typedef struct {
    uint8_t  e_ident[EI_NIDENT];
    uint16_t e_type, e_machine;
    uint32_t e_version, e_entry, e_phoff, e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum;
    uint16_t e_shentsize, e_shnum, e_shstrndx;
} elf32_ehdr_t;

typedef struct {
    uint32_t p_type, p_offset, p_vaddr, p_paddr;
    uint32_t p_filesz, p_memsz, p_flags, p_align;
} elf32_phdr_t;

/* a segment is valid only inside the user program region, and the kernel
 * lives far below it, so this also rules out overwriting the kernel. */
static int in_prog_region(uint32_t vaddr, uint32_t size) {
    if (vaddr < ELF_PROG_START || size > ELF_PROG_END - vaddr) return 0;
    return 1;
}

uint32_t elf_load(const uint8_t *blob, uint32_t len) {
    if (!blob || len < sizeof(elf32_ehdr_t)) { puts("elf: image too small\n"); return 0; }
    const elf32_ehdr_t *eh = (const elf32_ehdr_t *)blob;
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F') {
        puts("elf: bad magic\n"); return 0;
    }
    if (eh->e_ident[4] != ELFCLASS32) { puts("elf: not a 32-bit image\n"); return 0; }
    if (eh->e_ident[5] != ELFDATA2LSB) { puts("elf: not little-endian\n"); return 0; }
    if (eh->e_ident[6] != 1 || eh->e_version != 1) { puts("elf: bad version\n"); return 0; }
    if (eh->e_type != ET_EXEC) { puts("elf: not an executable\n"); return 0; }
    if (eh->e_machine != EM_386) { puts("elf: not i386\n"); return 0; }
    if (eh->e_phentsize != sizeof(elf32_phdr_t) || eh->e_phnum > 16) {
        puts("elf: bad program headers\n"); return 0;
    }
    if (eh->e_phoff > len ||
        (uint32_t)eh->e_phnum * sizeof(elf32_phdr_t) > len - eh->e_phoff) {
        puts("elf: program headers outside image\n"); return 0;
    }
    if (!in_prog_region(eh->e_entry, 1)) { puts("elf: entry outside program region\n"); return 0; }

    const elf32_phdr_t *ph = (const elf32_phdr_t *)(blob + eh->e_phoff);
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        if (ph[i].p_memsz < ph[i].p_filesz) { puts("elf: bad segment size\n"); return 0; }
        if (ph[i].p_offset > len || ph[i].p_filesz > len - ph[i].p_offset) {
            puts("elf: segment outside image\n"); return 0;
        }
        if (!in_prog_region(ph[i].p_vaddr, ph[i].p_memsz)) {
            puts("elf: segment outside program region\n"); return 0;
        }
        memcpy((void *)ph[i].p_vaddr, blob + ph[i].p_offset, ph[i].p_filesz);
        memset((void *)(ph[i].p_vaddr + ph[i].p_filesz), 0, ph[i].p_memsz - ph[i].p_filesz);
    }
    return eh->e_entry;
}

/* one argument is copied at most this long (longer ones are cut) */
#define ELF_MAX_ARG_LEN 64

/* jump to ring 3 the same way ring3_test does: an iret frame on the user
 * stack (ss/esp/eflags/cs/eip). Before that, the program's initial stack
 * is built at the top of the program region: the argument strings, then
 * the argv pointer array (NULL-terminated), then argc, so the program
 * starts with esp pointing at argc. The iret frame goes below that. */
static void elf_run(uint32_t entry, int argc, char **argv) {
    if (argc < 1 || argc > ELF_MAX_ARGV) { puts("elf: bad argc\n"); return; }
    /* measure first: the whole stack frame must stay well above the
     * loaded segments, which live at the bottom of the region. */
    uint32_t total = 4 * (argc + 1) + 4;
    for (int i = 0; i < argc; i++) {
        uint32_t len = 0;
        while (argv[i][len] && len < ELF_MAX_ARG_LEN - 1) len++;
        total += len + 1;
    }
    if (total > 4096) { puts("elf: args too big\n"); return; }
    puts("elf: loaded, jumping to ring 3...\n");
    uint8_t *p = (uint8_t *)ELF_PROG_END;   /* user stack, grows down */
    uint32_t arg_ptrs[ELF_MAX_ARGV + 1];
    for (int i = argc - 1; i >= 0; i--) {
        uint32_t len = 0;
        while (argv[i][len] && len < ELF_MAX_ARG_LEN - 1) len++;
        p -= len + 1;
        memcpy(p, argv[i], len);
        p[len] = 0;
        arg_ptrs[i] = (uint32_t)p;
    }
    arg_ptrs[argc] = 0;
    p = (uint8_t *)((uint32_t)p & ~3u);    /* keep the array aligned */
    p -= 4 * (argc + 1);
    memcpy(p, arg_ptrs, 4 * (argc + 1));
    p -= 4;
    *(uint32_t *)p = (uint32_t)argc;
    uint32_t user_esp = (uint32_t)p;
    uint32_t *sp = (uint32_t *)user_esp;
    *--sp = 0x23;                        /* ss (user data, RPL 3) */
    *--sp = user_esp;                    /* esp */
    *--sp = 0x202;                       /* eflags (IF set) */
    *--sp = 0x1B;                        /* cs (user code, RPL 3) */
    *--sp = entry;                       /* eip */
    __asm__ volatile("mov %0, %%esp\n\tiret" :: "r"(sp) : "memory");
    __builtin_unreachable();
}

/* one program at a time in the fixed 1 MB region: elftest and exec share
 * it, so a second load would clobber the running program's memory. */
static int elf_busy(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        if (i != cur && tasks[i].state &&
            (tasks[i].entry == elf_run_test || tasks[i].entry == elf_exec_task))
            return 1;
    }
    return 0;
}

void elf_run_test(void) {
    if (elf_busy()) { puts("elf test already running\n"); return; }
    uint32_t size = (uint32_t)(elftest_blob_end - elftest_blob_start);
    uint32_t entry = elf_load(elftest_blob_start, size);
    if (!entry) return;                 /* elf_load already said why */
    char *argv[] = { "elftest" };
    elf_run(entry, 1, argv);
}

/* load and run an ELF program stored in the filesystem. Prints a short
 * reason and returns (the task then exits) when the file is missing or
 * the image is not a valid ELF. */
void elf_run_file(const char *name, int argc, char **argv) {
    if (elf_busy()) { puts("elf program already running\n"); return; }
    file_t *f = fs_find(name);
    if (!f) { puts("no such file\n"); return; }
    uint32_t entry = elf_load((const uint8_t *)f->data, f->size);
    if (!entry) return;                 /* elf_load already said why */
    elf_run(entry, argc, argv);
}

/* the line exec was asked for: the shell copies it here before spawning,
 * because task_spawn takes no argument and the shell's line buffer is
 * reused as soon as the new task runs. */
static char exec_line[80];

void elf_set_exec_line(const char *line) {
    int i = 0;
    while (line[i] && i < 79) { exec_line[i] = line[i]; i++; }
    exec_line[i] = 0;
}

/* split the stored line into argv in place; returns argc. */
static int split_line(char *line, char **argv) {
    int argc = 0;
    char *p = line;
    while (*p && argc < ELF_MAX_ARGV) {
        while (*p == ' ') p++;
        if (!*p) break;
        argv[argc++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    while (*p == ' ') p++;
    if (*p) puts("elf: too many args, extras ignored\n");
    return argc;
}

/* spawnable task: split the stored exec line and run the file it names
 * with the rest of the line as its arguments. */
void elf_exec_task(void) {
    char *argv[ELF_MAX_ARGV];
    int argc = split_line(exec_line, argv);
    if (argc == 0) { puts("usage: exec <file> [args...]\n"); return; }
    elf_run_file(argv[0], argc, argv);
}
