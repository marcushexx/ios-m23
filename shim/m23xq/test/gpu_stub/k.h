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
#define clock_interval_to_deadline(a, b, d) (*(d) = 0)
#define assert_wait_deadline(a, b, d) ((void)(d), 0)
#define thread_block(x) ((void)0)
#define mach_absolute_time() 0ull
#define absolutetime_to_nanoseconds(a, p) (*(p) = (a))
#define thread_deallocate(t) ((void)(t))
#define delay(x) ((void)0)
vm_offset_t ml_static_ptovirt(uint64_t);
int PE_parse_boot_argn(const char *, void *, int);
int SecureDTLookupEntry(void *, const char *, DTEntry *);
int SecureDTGetProperty(DTEntry, const char *, void const **, unsigned *);
int kernel_thread_start(void (*)(void *, wait_result_t), void *, thread_t *);
vm_offset_t ml_io_map(vm_offset_t, vm_size_t);
vm_offset_t ml_io_map_wcomb(vm_offset_t, vm_size_t);
