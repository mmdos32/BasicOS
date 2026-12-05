/* elftest_blob.S - embed the built test ELF (tools/elftest.elf) into the
 * kernel image as a byte blob in .rodata, so the loader can read it from
 * RAM at boot. The path is relative to the repo root (make runs there).
 * The blob is read-only data: the loader only copies out of it. */
    .section .rodata
    .globl elftest_blob_start
    .globl elftest_blob_end
elftest_blob_start:
    .incbin "tools/elftest.elf"
elftest_blob_end:
