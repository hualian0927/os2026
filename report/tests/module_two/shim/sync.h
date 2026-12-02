#ifndef MODULE_TWO_SYNC_H
#define MODULE_TWO_SYNC_H
#include <riscv.h>
static inline void intr_enable(void) { test_sstatus |= SSTATUS_SIE; }
static inline void intr_disable(void) { test_sstatus &= ~SSTATUS_SIE; }
#define local_intr_save(x) do { (x) = test_sstatus & SSTATUS_SIE; intr_disable(); } while (0)
#define local_intr_restore(x) do { if (x) intr_enable(); } while (0)
typedef volatile bool lock_t;
static inline void lock_init(lock_t *p) { *p = 0; }
static inline void lock(lock_t *p) { *p = 1; }
static inline void unlock(lock_t *p) { *p = 0; }
#endif
