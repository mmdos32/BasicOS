/* elf.h - a small ELF32 loader: parse an ET_EXEC/EM_386 image from RAM
 * and run it in ring 3. Loaded programs live in one fixed user region
 * (see below); the kernel never maps anything else user-accessible. */
#ifndef BASIC_ELF_H
#define BASIC_ELF_H

#include <stdint.h>

/* user program region: 8 MB..9 MB, identity-mapped user-accessible by
 * paging_init(). The test program links at ELF_PROG_START and uses the
 * top of the region as its stack. */
#define ELF_PROG_START 0x800000u
#define ELF_PROG_END   0x900000u

/* max arguments an exec line can carry (the shell line is 80 chars,
 * so this is plenty); longer argument lists are truncated with a note. */
#define ELF_MAX_ARGV 16

/* the test ELF embedded in the kernel image (see elftest_blob.S) */
extern const uint8_t elftest_blob_start[];
extern const uint8_t elftest_blob_end[];

/* Load an ELF image from RAM into the user program region. Returns the
 * entry point on success, 0 on failure (a short reason is printed). */
uint32_t elf_load(const uint8_t *blob, uint32_t len);

/* spawnable task: load the embedded test ELF and jump to it in ring 3
 * (same iret pattern as ring3_test in syscall.c). */
void elf_run_test(void);

/* load and run an ELF program stored in the filesystem (see fs.c),
 * with argc/argv placed on the program's initial stack (argv[0] is the
 * file name). Prints a short reason and returns on a missing file or
 * a bad image. */
void elf_run_file(const char *name, int argc, char **argv);

/* remember the whole exec line for the next exec task; the shell calls
 * this before spawning, because task_spawn takes no argument and the
 * shell's line buffer is reused as soon as the new task runs. */
void elf_set_exec_line(const char *line);

/* spawnable task: split the stored exec line and run the file it names
 * with the rest of the line as its arguments. */
void elf_exec_task(void);

#endif
