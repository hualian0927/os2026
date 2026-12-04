/* lab5 function1/2 integration 2412351: real user-origin SYS_exec. */
#include <stdio.h>
#include <ulib.h>
#include <string.h>
#include <elf.h>
#include <error.h>

static unsigned char image[4096] __attribute__((aligned(8)));

int
main(void)
{
    int pid = fork(), code;
    assert(pid >= 0);
    if (pid == 0) {
        /* Invalid ELF must leave this process's old image executable. */
        assert(exec("bad", image, sizeof(image)) == -E_INVAL_ELF);
        struct elfhdr *elf = (struct elfhdr *)image;
        elf->e_magic = ELF_MAGIC;
        elf->e_elf[0] = 2;
        elf->e_elf[1] = 1;
        elf->e_elf[2] = 1;
        elf->e_type = 2;
        elf->e_machine = 243;
        elf->e_version = 1;
        elf->e_entry = 0x800000;
        elf->e_ehsize = sizeof(*elf);
        elf->e_phoff = sizeof(*elf);
        elf->e_phentsize = sizeof(struct proghdr);
        elf->e_phnum = 1;
        struct proghdr *ph = (struct proghdr *)(image + sizeof(*elf));
        ph->p_type = ELF_PT_LOAD;
        ph->p_flags = ELF_PF_R | ELF_PF_X;
        ph->p_offset = 256;
        ph->p_va = elf->e_entry;
        ph->p_filesz = ph->p_memsz = 16;
        ph->p_align = 1;
        /* RV64: li a0,SYS_exit(1); li a1,42; ecall; j . */
        const unsigned instructions[] = {0x00100513, 0x02a00593, 0x00000073, 0x0000006f};
        memcpy(image + 256, instructions, sizeof(instructions));
        exec("user-exec", image, sizeof(image));
        panic("successful exec returned to its old image");
    }
    assert(waitpid(pid, &code) == 0 && code == 42);
    cprintf("exectest pass: user ELF buffer survived old-mm replacement, new image exited 42.\n");
    return 0;
}
