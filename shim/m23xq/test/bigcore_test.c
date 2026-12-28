/* Host test for the fast-core preference (0109): big.inc is the block between
 * "#if defined(ARM64_BOARD_CONFIG_SWEET)" and its #endif in sched_prim.c. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef struct pset { uint32_t avail, urgent, rt; } *processor_set_t;
enum { PROCESSOR_OFF_LINE, PROCESSOR_IDLE, PROCESSOR_DISPATCHING, PROCESSOR_RUNNING };
typedef struct processor { processor_set_t processor_set; int state, current_pri, cpu_id; bool is_recommended; } *processor_t;
typedef struct thread { uint64_t id; int sched_pri; } *thread_t;
#define PROCESSOR_NULL ((processor_t)0)
#define os_atomic_load(p, m) (*(p))
#define os_atomic_store(p, v, m) (*(p) = (v))
#define os_atomic_inc_orig(p, m) ((*(p))++)
#define os_atomic_inc(p, m) (++*(p))
#define thread_tid(t) ((unsigned long long)(t)->id)
#define NSEC_PER_USEC 1000
#define THREAD_UNINT 0
#define THREAD_CONTINUE_NULL 0
#define clock_interval_to_deadline(a, b, d) (*(d) = (a))
#define assert_wait_deadline(a, b, d) (0)
static struct pset ps; static struct processor pr[8]; static processor_t processor_array[8];
static struct thread th[6]; static thread_t cur; static int cpu, arg, blocks, bad;
static thread_t current_thread(void) { return cur; }
static int cpu_number(void) { return cpu; }
static int thread_block(int x) { (void)x; blocks++; return 0; }
static int PE_parse_boot_argn(const char *n, void *p, int l) { (void)l; if (strcmp(n, "sweetbig") || !arg) return 0; *(int *)p = arg; return 1; }
static bool processor_is_fast_track_candidate_for_realtime_thread(processor_set_t s, processor_t p) { return (s->avail & ~s->urgent & ~s->rt) >> p->cpu_id & 1; }
#define ARM64_BOARD_CONFIG_SWEET 1
#include "big.inc"
static void reset(void) { ps = (struct pset){0xff, 0, 0}; for (int i = 0; i < 8; i++) { pr[i] = (struct processor){&ps, PROCESSOR_IDLE, 0, i, true}; processor_array[i] = &pr[i]; } }
static void ck(const char *w, int got, int want) { bad += got != want; printf("%s %s: %d (want %d)\n", got == want ? "PASS" : "FAIL", w, got, want); }
static int pick(int t) { processor_t p = sweet_big_wanted(&th[t]) ? sweet_big_choose(&ps, &th[t]) : PROCESSOR_NULL; return p ? p->cpu_id : -1; }
int main(void)
{
	for (int i = 0; i < 6; i++) th[i] = (struct thread){100 + i, 47};
	reset(); cur = &th[0]; sweet_big_prefer_current(); ck("off without sweetbig", pick(0), -1); ck("off: no block", blocks, 0);
	sweet_big_on = -1; arg = 1766; sweet_big_prefer_current(); ck("idle", pick(0), 6); ck("other thread", pick(1), -1); ck("moves off a small core", blocks, 1);
	pr[6].state = PROCESSOR_RUNNING; pr[6].current_pri = 31; ck("6 busy, 7 idle", pick(0), 7);
	pr[7].state = PROCESSOR_RUNNING; pr[7].current_pri = 80; ck("preempts lower priority", pick(0), 6);
	pr[6].current_pri = 47; ck("equal priority left alone", pick(0), -1);
	sweet_big_prefer_current(); ck("no move when both busy", blocks, 1);
	reset(); ps.urgent = 0x40; ck("6 has an urgent AST", pick(0), 7); ps.avail = 0x3f; ck("big cores offline", pick(0), -1);
	reset(); pr[6].is_recommended = false; processor_array[7] = 0; ck("not recommended, not present", pick(0), -1);
	reset(); cpu = 6; sweet_big_prefer_current(); ck("already on a big core", blocks, 1); ck("hits", (int)sweet_big_hits, 1);
	for (int i = 1; i < 5; i++) { cur = &th[i]; sweet_big_prefer_current(); } ck("oldest of five dropped", pick(0), -1); ck("newest kept", pick(4), 6);
	printf("%d failed\n", bad); return bad != 0;
}
