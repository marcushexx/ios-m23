#!/usr/bin/env python3
"""Runs the shaders of eagl/sweeteagl_effects.h on the host's Mesa (llvmpipe, no window)
and compares every pixel with the same arithmetic in Python.
usage: LIBGL_ALWAYS_SOFTWARE=1 effects_test.py <effects_test program>"""
import ctypes as C, random, re, subprocess, sys
from pathlib import Path

egl = C.CDLL('libEGL.so.1')
egl.eglGetProcAddress.restype = C.c_void_p
egl.eglGetProcAddress.argtypes = [C.c_char_p]
F, I, V = C.c_float, C.c_int, C.c_void_p


def fn(name, res, *args):
    return C.CFUNCTYPE(res, *args)(egl.eglGetProcAddress(name.encode()))


dpy = fn('eglGetPlatformDisplayEXT', V, C.c_uint, V, V)(0x31DD, None, None)
egl.eglInitialize.argtypes = [V] * 3
egl.eglCreateContext.restype = V
egl.eglCreateContext.argtypes = egl.eglMakeCurrent.argtypes = [V] * 4
assert egl.eglInitialize(dpy, None, None)
egl.eglBindAPI(0x30A0)
ctx = egl.eglCreateContext(dpy, None, None, (I * 3)(0x3098, 3, 0x3038))
assert egl.eglMakeCurrent(dpy, None, None, ctx)

sh, src, comp, siv, slog = (fn('glCreateShader', I, I), fn('glShaderSource', None, I, I, V, V),
    fn('glCompileShader', None, I), fn('glGetShaderiv', None, I, I, V), fn('glGetShaderInfoLog', None, I, I, V, V))
prog, att, link, piv, use, loc = (fn('glCreateProgram', I), fn('glAttachShader', None, I, I),
    fn('glLinkProgram', None, I), fn('glGetProgramiv', None, I, I, V), fn('glUseProgram', None, I),
    fn('glGetUniformLocation', I, I, C.c_char_p))
u1, u4, um = fn('glUniform1i', None, I, I), fn('glUniform4fv', None, I, I, V), fn('glUniformMatrix4fv', None, I, I, I, V)
gentex, bindtex, act, img, tpar = (fn('glGenTextures', None, I, V), fn('glBindTexture', None, I, I),
    fn('glActiveTexture', None, I), fn('glTexImage2D', None, I, I, I, I, I, I, I, I, V), fn('glTexParameteri', None, I, I, I))
genfb, bindfb, fbtex = (fn('glGenFramebuffers', None, I, V), fn('glBindFramebuffer', None, I, I),
    fn('glFramebufferTexture2D', None, I, I, I, I, I))
vap, eva, draw, read, vp, en, dis, bf, err = (fn('glVertexAttribPointer', None, I, I, I, I, I, V),
    fn('glEnableVertexAttribArray', None, I), fn('glDrawArrays', None, I, I, I),
    fn('glReadPixels', None, I, I, I, I, I, I, V), fn('glViewport', None, I, I, I, I), fn('glEnable', None, I),
    fn('glDisable', None, I), fn('glBlendFunc', None, I, I), fn('glGetError', I))

here = Path(__file__).resolve().parent
slots = (here / '../eagl/sweeteagl_slots.c').read_text()
vs = ''.join(l.encode().decode('unicode_escape') for l in
    re.findall(r'"(.*)"', re.search(r'fallback_vs\[\] =\n(.*?);\n\s*static', slots, re.S).group(1)))


def program(which):
    p = prog()
    for kind, text in ((0x8B31, vs), (0x8B30, subprocess.check_output([sys.argv[1], which], text=True))):
        s, t, ok, log = sh(kind), C.c_char_p(text.encode()), I(), C.create_string_buffer(2000)
        src(s, 1, C.byref(t), None); comp(s); siv(s, 0x8B81, C.byref(ok)); slog(s, 2000, None, log)
        assert ok.value, log.value.decode()
        att(p, s)
    ok = I()
    link(p); piv(p, 0x8B82, C.byref(ok))
    assert ok.value
    return p


W, H = 16, 8


def texture(unit, data, w, h):
    t = I()
    gentex(1, C.byref(t)); act(0x84C0 + unit); bindtex(0xDE1, t.value)
    img(0xDE1, 0, 0x8058, w, h, 0, 0x1908, 0x1401, bytes(data))
    for k, v in ((0x2801, 0x2600), (0x2800, 0x2600), (0x2802, 0x812F), (0x2803, 0x812F)):
        tpar(0xDE1, k, v)
    return t.value


def premul(rng):
    out = []
    for _ in range(W * H):
        a = rng.choice((0, 255, rng.randrange(256)))
        out += [rng.randrange(a + 1) for _ in range(3)] + [a]
    return out


sat = lambda x: min(max(x, 0.0), 1.0)
mat = lambda m, c: [sum(m[4 * k + i] * c[k] for k in range(4)) + m[16 + i] for i in range(4)]


def matrix(s, d, m, cm):
    r = mat(m, s)
    return r[:3] + [sat(r[3])]


def vibrant(s, d, m, cm):
    a = max(d[3], 1e-4)
    r = mat(m, [d[0] / a, d[1] / a, d[2] / a, d[3]])
    r[3] = sat(r[3])
    return [sat(r[i] * r[3]) * s[3] for i in range(3)] + [r[3] * s[3]]


def homebar(s, d, m, cm):
    l = .2126 * s[0] + .7152 * s[1] + .0722 * s[2]
    c = cm[min(int(l * 16), 15)]
    a = [sat(x + y) * m[4] for x, y in zip((c, c, c, 1), m)]
    b = [x + y * (1 - a[3]) for x, y in zip(a, s)]
    t = [x * m[5] for x in b]
    o = []
    for x, y in zip(b[:3], t[:3]):
        k = 2 * (y * b[3] + x * (t[3] - y)) - t[3] * b[3] if x >= .5 * b[3] else 2 * x * y
        o.append(x * (1 - t[3]) + y * (1 - b[3]) + k)
    return o + [b[3] + t[3] - t[3] * b[3]]


rng = random.Random(23)
worst = skipped = 0
for which, ref, rect in (('m', matrix, 0), ('v', vibrant, 1), ('h', homebar, 1), ('c', None, 1)):
    p = program(which)
    use(p)
    for case in range(24):
        blend = case % 2
        s, d = premul(rng), premul(rng)
        cm = [rng.randrange(256) for _ in range(16)]
        act(0x84C2)
        target = texture(2, d, W, H)
        texture(0, s, W, H)
        texture(1, [x for c in cm for x in (c, 0, 0, 255)], 16, 1)
        fb = I()
        genfb(1, C.byref(fb)); bindfb(0x8D40, fb.value); fbtex(0x8D40, 0x8CE0, 0xDE1, target, 0)
        vp(0, 0, W, H)
        if which == 'h':
            m = [rng.uniform(-.5, .5) for _ in range(4)] + [rng.random(), rng.random()] + [0] * 14
        elif which == 'c':      # whole texels, the test's textures are not interpolated
            off = [(rng.randrange(4), rng.randrange(4)) for _ in range(4)]
            m = [z for x, y in off for z in (x / W, y / H)] + [0] * 12
        else:
            m = [rng.uniform(-.6, 1.2) for _ in range(16)] + [rng.uniform(-.2, .3) for _ in range(4)]
        um(loc(p, b'mvp'), 1, 0, (F * 16)(2 / W, 0, 0, 0, 0, 2 / H, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1))
        for n, v in ((b'tex', 0), (b'map', 1), (b'rect', rect), (b'over', 1 - blend)):
            u1(loc(p, n), v)
        u4(loc(p, b'texmat'), 1, (F * 4)(1 / W, 1 / H, 0, 0))
        u4(loc(p, b'm'), 5, (F * 20)(*m))
        quad = (F * 8)(0, 0, W, 0, 0, H, W, H)
        vap(0, 2, 0x1406, 0, 0, quad); eva(0)
        vap(2, 2, 0x1406, 0, 0, quad); eva(2)
        (en if blend else dis)(0xBE2); bf(1, 0x303)
        draw(5, 0, 4)
        out = (C.c_ubyte * (4 * W * H))()
        read(0, 0, W, H, 0x1908, 0x1401, out)
        assert err() == 0
        for i in range(W * H):
            S, D = [x / 255 for x in s[4 * i:4 * i + 4]], [x / 255 for x in d[4 * i:4 * i + 4]]
            if which == 'h':        # brightness on the edge of two map texels may round to either
                l = 16 * (.2126 * S[0] + .7152 * S[1] + .0722 * S[2])
                if abs(l - round(l)) < 1 / 64:
                    skipped += 1
                    continue
            if which == 'c':
                px = [(min(max(i % W + a * x, 0), W - 1), min(max(i // W + b * y, 0), H - 1))
                      for x, y in off for a in (1, -1) for b in (1, -1)]
                r = [sum(s[4 * (y * W + x) + k] for x, y in px) / 16 / 255 for k in range(4)]
            else:
                r = ref(S, D, m, [x / 255 for x in cm])
            if blend:
                r = [sat(x) + y * (1 - sat(r[3])) for x, y in zip(r, D)]
            elif which == 'v':
                r = [x + y * (1 - r[3]) for x, y in zip(r, D)]
            for k in range(4):
                e = abs(sat(r[k]) * 255 - out[4 * i + k])
                worst = max(worst, e)
                assert e <= 1.6, (which, case, i, k, r, out[4 * i + k])
    print({'m': 'matrix', 'v': 'vibrancy', 'h': 'home bar', 'c': 'capture'}[which], 'ok')
print('largest difference %.2f of 255, %d edge pixels skipped' % (worst, skipped))
