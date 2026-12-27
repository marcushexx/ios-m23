/* Just enough of the kernel headers for gpu_test.c. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
typedef unsigned long vm_offset_t, vm_size_t;
typedef int wait_result_t; typedef int thread_t; typedef const char *DTEntry;
typedef struct { unsigned long paddr, length; } DTMemoryMapRange;
#define kSuccess 0
#define KERN_SUCCESS 0
#define PAGE_MASK 0x3fffu
#define NSEC_PER_MSEC 1000000ull
#define THREAD_UNINT 0
#define THREAD_CONTINUE_NULL 0
#define clock_interval_to_deadline(a, b, d) (*(d) = sim_now() + (uint64_t)(a) * (b))
#define assert_wait_deadline(a, b, d) (sim_deadline(d), 0)
#define thread_block(x) sim_block()
#define mach_absolute_time() sim_now()
#define absolutetime_to_nanoseconds(a, p) (*(p) = (a))
#define thread_deallocate(t) ((void)(t))
#define delay(x) sim_delay(x)
uint64_t sim_now(void);            /* simulated time, ns */
void sim_deadline(uint64_t), sim_block(void), sim_delay(unsigned);
vm_offset_t ml_static_ptovirt(uint64_t);
int PE_parse_boot_argn(const char *, void *, int);
int SecureDTLookupEntry(void *, const char *, DTEntry *);
int SecureDTGetProperty(DTEntry, const char *, void const **, unsigned *);
int kernel_thread_start(void (*)(void *, wait_result_t), void *, thread_t *);
vm_offset_t ml_io_map(vm_offset_t, vm_size_t);
vm_offset_t ml_io_map_wcomb(vm_offset_t, vm_size_t);
/* stage 6: locks, contiguous kernel memory, caches */
typedef unsigned ppnum_t; typedef uint64_t addr64_t; typedef int *vm_map_t, *pmap_t;
#define NSEC_PER_USEC 1000ull
#define PAGE_SIZE 0x4000u
#define TRUE 1
#define KMA_DATA 0
#define KMA_ZERO 0
#define VM_KERN_MEMORY_IOKIT 0
#define kernel_map ((vm_map_t)0)
#define kernel_pmap ((pmap_t)0)
#define ptoa_64(p) ((uint64_t)(p) << 14)
#define LCK_GRP_DECLARE(n, s) int n
#define LCK_MTX_DECLARE(n, g) int n
void lck_mtx_lock(int *), lck_mtx_unlock(int *);
int kmem_alloc_contig(vm_map_t, vm_offset_t *, vm_size_t, vm_offset_t, ppnum_t, ppnum_t, int, int);
void kmem_free(vm_map_t, vm_offset_t, vm_size_t);
void flush_dcache64(addr64_t, unsigned, int);
