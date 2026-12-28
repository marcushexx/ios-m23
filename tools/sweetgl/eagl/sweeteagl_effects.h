/*
 * M23: the Core Animation effects its GL renderer has no shader for, drawn by
 * our own programs instead of a plain copy (included by sweeteagl_slots.c).
 *
 *   45  vibrancy: the picture already in the target, through a 4x5 colour
 *       matrix, where the element covers it
 *   20  colour matrix on a premultiplied source
 *   53  the home bar: the source's brightness through a colour map
 *   28  what is behind an element, copied at less than a quarter of its size:
 *       the mean of 16 points
 *
 * Their parameters never reach GL: CA's function_uniform drops them when it
 * has no program. So once the shader builder shows us CA's context object
 * (sweeteagl_slots.c, shader_note) we give that one object a copy of its
 * vtable whose function_uniform also keeps the values. The object also holds
 * the function id of the draw being made, where the last shader key we saw
 * may be of an earlier one. Offsets are of the iOS 16.7.16 QuartzCore on the
 * phone; anything that does not match leaves the object alone.
 * SWEETEAGL_EFFECTS=0 turns this off.
 */
#ifndef SWEETEAGL_EFFECTS_H
#define SWEETEAGL_EFFECTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FX_MATRIX               20u
#define FX_VIBRANT              45u
#define FX_HOMEBAR              53u
#define FX_CAPTURE              28u

#define FX_QC_FUNCTION_UNIFORM  0x22e1acul      /* CA::OGL::GLContext::function_uniform */
#define FX_VT_UNIFORM           (0x388u / 8u)
#define FX_VT_WORDS             0x200u          /* more than the class has; the copy may run into its neighbour */
#define FX_OBJ_STATE            0x10u
#define FX_OBJ_DISPATCH         0x7f8u
#define FX_OBJ_MATRIX           0x7d0u          /* -> the pixel-to-clip matrix in use, float[16] */
#define FX_OBJ_TRANSFORM        0x2f8u          /* -> double[16] applied before it, or NULL */
#define FX_STATE_ID             0x10u
#define FX_STATE_TEXMAT         0x60u           /* unit 0: scale x, y, offset x, y */
#define FX_STATE_TARGET         0x90u
#define FX_OBJS                 4u

typedef void (*fx_uniform_fn)(void *obj, unsigned idx, size_t comps, size_t count, const float *v);

struct fx_obj {
	void *obj, *gli;                        /* CA's context object and the slots' context */
	const void **vt;                        /* our vtable, after its two header words */
	fx_uniform_fn orig;
	unsigned id, have;                      /* the function the values are for, and which came */
	float u[3][20];
};
static struct fx_obj fx_objs[FX_OBJS];

static void *
fx_ptr(const void *base, size_t off)
{
	void *p;
	memcpy(&p, (const char *)base + off, sizeof(p));
	return p;
}

/* the record for a slot context, if its object still is the one we changed */
static struct fx_obj *
fx_find(const void *gli)
{
	for (unsigned i = 0; i < FX_OBJS; i++) {
		struct fx_obj *o = &fx_objs[i];
		if (o->obj != NULL && o->gli == gli) {
			/* a destroyed object has its class's vtable back, or none */
			return fx_ptr(o->obj, 0) == (const void *)o->vt ? o : NULL;
		}
	}
	return NULL;
}

static unsigned
fx_state_id(const struct fx_obj *o)
{
	const unsigned char *st = fx_ptr(o->obj, FX_OBJ_STATE);
	return st ? st[FX_STATE_ID] : 0;
}

/*
 * The matrix CA would give its own program for this draw, put together as
 * GLContext::update_shader does. It uploads it only to programs it has, so the
 * last one uploaded may belong to another element.
 */
static bool
fx_matrix(const struct fx_obj *o, float out[16])
{
	const void *p = fx_ptr(o->obj, FX_OBJ_MATRIX), *t = fx_ptr(o->obj, FX_OBJ_TRANSFORM);
	float m[16];
	double a[16];
	if (p == NULL) {
		return false;
	}
	memcpy(m, p, sizeof(m));
	if (m[0] == 0.0f && m[1] == 0.0f) {
		return false;                   /* never set */
	}
	memcpy(out, m, sizeof(m));
	if (t != NULL) {
		memcpy(a, t, sizeof(a));
		for (unsigned i = 0; i < 16; i++) {
			double s = 0;
			for (unsigned k = 0; k < 4; k++) {
				s += a[i / 4 * 4 + k] * m[k * 4 + i % 4];
			}
			out[i] = (float)s;
		}
	}
	return true;
}

/* a function's value i has comps x count floats */
static bool
fx_shape_ok(unsigned id, unsigned idx, size_t comps, size_t count)
{
	switch (id) {
	case FX_MATRIX:
	case FX_VIBRANT:
		return idx == 0 && comps == 4 && count == 5;
	case FX_HOMEBAR:
		return count == 1 && ((idx == 0 && comps == 4) || ((idx == 1 || idx == 2) && comps == 1));
	case FX_CAPTURE:
		return idx == 0 && comps == 2 && count == 4;
	default:
		return false;
	}
}

static bool
fx_ready(const struct fx_obj *o, unsigned id)
{
	return o != NULL && o->id == id && o->have == (id == FX_HOMEBAR ? 7u : 1u);
}

static void
fx_uniform(void *obj, unsigned idx, size_t comps, size_t count, const float *v)
{
	struct fx_obj *o = NULL;
	for (unsigned i = 0; i < FX_OBJS && o == NULL; i++) {
		o = fx_objs[i].obj == obj ? &fx_objs[i] : NULL;
	}
	if (o == NULL) {
		return;                         /* cannot be: only recorded objects have our vtable */
	}
	o->orig(obj, idx, comps, count, v);     /* first: it may still draw what was queued */
	unsigned id = fx_state_id(o);
	if (v == NULL || !fx_shape_ok(id, idx, comps, count)) {
		return;
	}
	if (o->id != id || idx == 0) {
		o->id = id;
		o->have = 0;
	}
	memcpy(o->u[idx], v, comps * count * sizeof(*v));
	o->have |= 1u << idx;
}

/* obj: what the shader builder has as `this`; qc: where QuartzCore is loaded. Returns a word for the log, or NULL */
static const char *
fx_adopt(void *obj, void *gli, const void *qc)
{
	static int on = -1;
	if (on < 0) {
		const char *e = getenv("SWEETEAGL_EFFECTS");
		on = !(e && e[0] == '0');
	}
	if (!on || obj == NULL || ((uintptr_t)obj & 7) != 0 || fx_find(gli) != NULL) {
		return NULL;
	}
	const void *disp = fx_ptr(obj, FX_OBJ_DISPATCH);
	const void *const *vt = fx_ptr(obj, 0);
	if (disp == NULL || fx_ptr(disp, 0) != gli || vt == NULL || fx_ptr(obj, FX_OBJ_STATE) == NULL ||
	    (uintptr_t)vt[FX_VT_UNIFORM] - (uintptr_t)qc != FX_QC_FUNCTION_UNIFORM) {
		static bool said;
		const char *r = said ? NULL : "not CA's context as we know it, left alone";
		said = true;
		return r;
	}
	struct fx_obj *o = NULL;
	for (unsigned i = 0; i < FX_OBJS && o == NULL; i++) {
		struct fx_obj *c = &fx_objs[i];
		/* free, this address again, or this slot context's earlier object */
		o = c->obj == NULL || c->obj == obj || c->gli == gli ? c : NULL;
	}
	if (o == NULL) {
		return NULL;
	}
	const void **copy = o->vt ? o->vt - 2 : malloc((FX_VT_WORDS + 2) * sizeof(*copy));
	if (copy == NULL) {
		return NULL;
	}
	memcpy(copy, vt - 2, (FX_VT_WORDS + 2) * sizeof(*copy));
	o->vt = copy + 2;
	memcpy(&o->orig, &o->vt[FX_VT_UNIFORM], sizeof(o->orig));
	fx_uniform_fn mine = fx_uniform;
	memcpy(&o->vt[FX_VT_UNIFORM], &mine, sizeof(mine));
	o->gli = gli;
	o->id = o->have = 0;
	o->obj = obj;
	memcpy(obj, &o->vt, sizeof(o->vt));
	return "effect values are kept";
}

/* ---- the programs; fallback_vs feeds them. rect: texcoords are in texels, else texmat is applied ---- */

#define FX_FS_HEAD \
    "precision highp float;\n" \
    "uniform lowp sampler2D tex;\n" \
    "uniform int rect;\n" \
    "uniform vec4 texmat;\n" \
    "uniform vec4 m[5];\n" \
    "in highp vec2 vtc;\n" \
    "vec4 src() {\n" \
    "  return texture(tex, rect != 0 ? vtc / vec2(textureSize(tex, 0)) : vtc * texmat.xy + texmat.zw);\n" \
    "}\n"

static const char fx_fs_matrix[] =
    "#version 300 es\n"
    FX_FS_HEAD
    "out vec4 o;\n"
    "void main() {\n"
    "  vec4 s = src();\n"
    "  o = m[0] * s.r + m[1] * s.g + m[2] * s.b + m[3] * s.a + m[4];\n"
    "  o.a = clamp(o.a, 0.0, 1.0);\n"
    "}\n";

/* limited to full brightness before the mask, as CA's software renderer does: soft edges stay soft.
 * over: blending is off, so put the result over the target here */
static const char fx_fs_vibrant[] =
    "#version 300 es\n"
    "#extension GL_EXT_shader_framebuffer_fetch : require\n"
    FX_FS_HEAD
    "uniform int over;\n"
    "inout vec4 o;\n"
    "void main() {\n"
    "  vec4 d = o;\n"
    "  vec3 c = d.rgb / max(d.a, 0.0001);\n"
    "  vec4 r = m[0] * c.r + m[1] * c.g + m[2] * c.b + m[3] * d.a + m[4];\n"
    "  r.a = clamp(r.a, 0.0, 1.0);\n"
    "  r = vec4(clamp(r.rgb * r.a, 0.0, 1.0), r.a) * src().a;\n"
    "  o = over != 0 ? r + d * (1.0 - r.a) : r;\n"
    "}\n";

/* m[0]: added colour; m[1].x: how much of the map covers the source; m[1].y: strength of the overlay on itself */
static const char fx_fs_homebar[] =
    "#version 300 es\n"
    FX_FS_HEAD
    "uniform lowp sampler2D map;\n"
    "out vec4 o;\n"
    "void main() {\n"
    "  vec4 s = src();\n"
    "  float l = dot(s.rgb, vec3(0.2126, 0.7152, 0.0722));\n"
    "  vec4 a = clamp(vec4(vec3(texture(map, vec2(l, 0.5)).r), 1.0) + m[0], 0.0, 1.0) * m[1].x;\n"
    "  vec4 b = a + s * (1.0 - a.a);\n"
    "  vec4 t = b * m[1].y;\n"
    "  vec3 dark = 2.0 * b.rgb * t.rgb;\n"
    "  vec3 light = 2.0 * (t.rgb * b.a + b.rgb * (t.a - t.rgb)) - t.a * b.a;\n"
    "  o.rgb = b.rgb * (1.0 - t.a) + t.rgb * (1.0 - b.a) + mix(dark, light, step(vec3(0.5 * b.a), b.rgb));\n"
    "  o.a = b.a + t.a - t.a * b.a;\n"
    "}\n";

/* m[0], m[1]: four offsets in texture coordinates, each used with all four signs */
static const char fx_fs_capture[] =
    "#version 300 es\n"
    FX_FS_HEAD
    "out vec4 o;\n"
    "void main() {\n"
    "  vec2 c = rect != 0 ? vtc / vec2(textureSize(tex, 0)) : vtc * texmat.xy + texmat.zw;\n"
    "  o = vec4(0.0);\n"
    "  for (int i = 0; i < 4; i++) {\n"
    "    vec2 d = i == 0 ? m[0].xy : i == 1 ? m[0].zw : i == 2 ? m[1].xy : m[1].zw;\n"
    "    vec2 e = vec2(d.x, -d.y);\n"
    "    o += texture(tex, c + d) + texture(tex, c - d) + texture(tex, c + e) + texture(tex, c - e);\n"
    "  }\n"
    "  o /= 16.0;\n"
    "}\n";

#endif /* SWEETEAGL_EFFECTS_H */
