#ifndef MODULE_TWO_RISCV_H
#define MODULE_TWO_RISCV_H
#include <defs.h>
#define SSTATUS_SIE 2
#define SSTATUS_SPIE 32
#define SSTATUS_SPP 256
#define SSTATUS_SUM (1 << 18)
#define SSTATUS_UXL 0x0000000300000000ULL
#define SATP_MODE_SV39 8
#define RISCV_PGSHIFT 12
extern uintptr_t test_sstatus, test_satp;
#define read_csr(csr) test_##csr
#define write_csr(csr, value) (test_##csr = (value))
#endif
