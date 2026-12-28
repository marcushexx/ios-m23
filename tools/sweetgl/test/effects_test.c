/*
 * Host test for eagl/sweeteagl_effects.h: keeping CA's effect values, against
 * a made-up context object laid out like CA's. With an argument it prints one
 * shader (vs is in sweeteagl_slots.c) for effects_test.py.
 *   gcc -Wall -Wextra -Werror -I../eagl effects_test.c -o effects_test && ./effects_test
 */
#include <assert.h>
#include <stdio.h>
#include "sweeteagl_effects.h"

static char obj[0x800], state[0x200], qc[8];
static const void *vtable[FX_VT_WORDS + 2], *disp[2];
static int gli, calls;

static void
ca_uniform(void *o, unsigned i, size_t n, size_t c, const float *v)
{
	(void)o; (void)i; (void)n; (void)c; (void)v;
	calls++;
}

static void
call(unsigned i, size_t n, size_t c, const float *v)
{
	fx_uniform_fn f;
	const void **vt = fx_ptr(obj, 0);
	memcpy(&f, &vt[FX_VT_UNIFORM], sizeof(f));
	f(obj, i, n, c, v);
}

int
main(int argc, char **argv)
{
	if (argc > 1) {
		fputs(argv[1][0] == 'm' ? fx_fs_matrix : argv[1][0] == 'v' ? fx_fs_vibrant :
		    argv[1][0] == 'c' ? fx_fs_capture : fx_fs_homebar, stdout);
		return 0;
	}
	fx_uniform_fn f = ca_uniform;
	const void **vt = vtable + 2;
	void *st = state;
	const void *d = disp;
	float v[20];
	for (int i = 0; i < 20; i++) v[i] = (float)i;
	memcpy(&vt[FX_VT_UNIFORM], &f, sizeof(f));
	disp[0] = &gli;
	memcpy(obj, &vt, 8);
	memcpy(obj + FX_OBJ_STATE, &st, 8);
	memcpy(obj + FX_OBJ_DISPATCH, &d, 8);
	const void *base = (const void *)((uintptr_t)f - FX_QC_FUNCTION_UNIFORM);

	/* a different QuartzCore, or another slot context: untouched */
	fx_adopt(obj, &gli, qc);
	fx_adopt(obj, &calls, base);
	assert(fx_ptr(obj, 0) == (void *)vt && fx_find(&gli) == NULL);
	assert(fx_adopt(obj, &gli, base) != NULL);
	struct fx_obj *o = fx_find(&gli);
	assert(o != NULL && fx_ptr(obj, 0) != (void *)vt);
	assert(fx_adopt(obj, &gli, base) == NULL);      /* once */

	state[FX_STATE_ID] = 45;
	assert(!fx_ready(o, 45));
	call(0, 4, 5, v);
	assert(calls == 1 && fx_ready(o, 45) && !fx_ready(o, 20) && o->u[0][19] == 19.0f);
	state[FX_STATE_ID] = 53;
	call(0, 4, 1, v);
	call(1, 1, 1, v + 3);
	assert(!fx_ready(o, 53));
	call(2, 1, 1, v + 4);
	assert(fx_ready(o, 53) && o->u[1][0] == 3.0f && o->u[2][0] == 4.0f && !fx_ready(o, 45));
	call(3, 4, 5, v);                               /* shapes we do not know are not stored */
	call(0, 4, 100, v);
	state[FX_STATE_ID] = 61;
	call(0, 2, 1, v);
	assert(fx_ready(o, 53) && calls == 7);
	state[FX_STATE_ID] = 28;
	call(0, 2, 4, v);
	assert(fx_ready(o, 28) && o->u[0][7] == 7.0f);

	/* the matrix: none, plain, and after a transform (scale 2, 3 then move 10, 20) */
	float m[16] = { [0] = .5f, [5] = .25f, [10] = 1, [12] = -1, [13] = -1, [15] = 1 }, r[16];
	double t[16] = { [0] = 2, [5] = 3, [10] = 1, [12] = 10, [13] = 20, [15] = 1 };
	const void *pm = m, *pt = t;
	assert(!fx_matrix(o, r));
	memcpy(obj + FX_OBJ_MATRIX, &pm, 8);
	assert(fx_matrix(o, r) && memcmp(r, m, sizeof(m)) == 0);
	memcpy(obj + FX_OBJ_TRANSFORM, &pt, 8);
	assert(fx_matrix(o, r) && r[0] == 1.0f && r[5] == .75f && r[12] == 4.0f && r[13] == 4.0f && r[15] == 1.0f);

	/* destroyed: not ours any more; a new object at that address is taken again */
	memcpy(obj, &vt, 8);
	assert(fx_find(&gli) == NULL);
	assert(fx_adopt(obj, &gli, base) != NULL && fx_find(&gli) == o && !fx_ready(o, 53));
	puts("effects_test: ok");
	return 0;
}
