/*
 * Host test for redwood_drm.c against a fake SweetGPU and a stub IOSurface: BO
 * map, submit and wait, and that an imported surface is kept until it is closed.
 *   cc -DSWEETMETAL_HOST_TEST -I<tree with sweet/ and xf86drm.h> -Istub -I<mesa>/include \
 *      redwood_drm.c test/test_redwood_drm.c -lpthread
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#include "xf86drm.h"
#include "sweet/sweetdrm.h"
#include "drm-uapi/msm_drm.h"
#include <IOSurface/IOSurfaceRef.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

struct stub_surface { uint32_t id; int refs; uint32_t px[64 * 16]; };
static struct stub_surface surf = { .id = 77 };
IOSurfaceRef IOSurfaceLookup(IOSurfaceID id) { if (id != surf.id) { return NULL; } surf.refs++; return &surf; }
IOSurfaceID IOSurfaceGetID(IOSurfaceRef s) { return s->id; }
void *IOSurfaceGetBaseAddress(IOSurfaceRef s) { return s->px; }
size_t IOSurfaceGetAllocSize(IOSurfaceRef s) { return sizeof(s->px); }
size_t IOSurfaceGetBytesPerRow(IOSurfaceRef s) { (void)s; return 256; }
size_t IOSurfaceGetWidth(IOSurfaceRef s) { (void)s; return 64; }
size_t IOSurfaceGetHeight(IOSurfaceRef s) { (void)s; return 16; }
uint32_t IOSurfaceGetPixelFormat(IOSurfaceRef s) { (void)s; return 0x42475241; }
size_t IOSurfaceGetPlaneCount(IOSurfaceRef s) { (void)s; return 0; }
void CFRelease(const void *s) { ((struct stub_surface *)(uintptr_t)s)->refs--; }

static uint32_t fence[1024], seqno, freed, next = 1;
static int f_open(struct sweetdrm_info *i)
{
	*i = (struct sweetdrm_info){ 0x06010900, 0x80000, 0x100000, 710000, 1ull << 32, 1ull << 32, fence, 1 };
	return 0;
}
static int f_new(uint64_t size, uint32_t *h, uint64_t *va, void **cpu)
{
	*cpu = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	*h = next++;
	*va = (1ull << 32) + *h * 0x1000000ull;
	return 0;
}
static int f_import(uint32_t id, uint32_t *h, uint64_t *va, uint64_t *size)
{
	if (id != surf.id) { return ENOENT; }
	*h = next++;
	*va = (1ull << 32) + *h * 0x1000000ull;
	*size = 0x4000;
	return 0;
}
static int f_free(uint32_t h) { (void)h; freed++; return 0; }
static int f_submit(const struct sweetdrm_ib *ib, uint32_t n, uint32_t flags, uint32_t *seq)
{
	(void)ib; (void)n; (void)flags;
	*seq = ++seqno;
	return 0;
}
static int f_wait(uint32_t s, uint32_t ms) { (void)ms; fence[0] = s; return 0; }
static const struct sweetdrm_backend fake = { f_open, f_new, f_import, f_free, f_submit, f_wait, NULL };
const struct sweetdrm_backend sweetdrm_iokit_backend = { f_open, f_new, f_import, f_free, f_submit, f_wait, NULL };

int
main(void)
{
	CHECK(strcmp(getenv("FD_MESA_DEBUG"), "nogmem,noubwc,inorder") == 0);
	sweetdrm_set_backend(&fake);
	int fd = drmOpenWithType("msm", NULL, DRM_NODE_RENDER);
	CHECK(fd >= 0);
	struct drm_msm_gem_new gn = { .size = 0x4000, .flags = MSM_BO_WC };
	CHECK(drmCommandWriteRead(fd, DRM_MSM_GEM_NEW, &gn, sizeof(gn)) == 0);
	uint32_t *p = redwood_drm_map(fd, gn.handle, 0x4000);
	CHECK(p != MAP_FAILED);
	p[0] = 5;
	redwood_drm_unmap(fd, gn.handle, p);
	CHECK(redwood_drm_map(fd, gn.handle, 0x4000) == p && p[0] == 5);
	CHECK(redwood_drm_map(fd, 999, 0x4000) == MAP_FAILED);

	struct redwood_drm_surface s = { .surface = 77 };
	CHECK(redwood_drm_surface(fd, &s) == 0 && s.width == 64 && s.height == 16 && s.row_bytes == 256 && surf.refs == 0);
	s.surface = 5;
	CHECK(redwood_drm_surface(fd, &s) == -1);
	uint32_t h = 0;
	CHECK(drmPrimeFDToHandle(fd, 5, &h) == -1 && errno == ENOENT);
	CHECK(drmPrimeFDToHandle(fd, 77, &h) == 0 && h != 0 && surf.refs == 1);
	CHECK(redwood_drm_map(fd, h, 4096) == surf.px);

	struct drm_msm_gem_submit_bo bos[2] = { { .handle = gn.handle }, { .handle = h } };
	struct drm_msm_gem_submit_cmd cmd = { .type = MSM_SUBMIT_CMD_BUF, .submit_idx = 0, .size = 8 };
	struct drm_msm_gem_submit sub = { .flags = MSM_PIPE_3D0, .nr_bos = 2, .nr_cmds = 1,
		.bos = (uintptr_t)bos, .cmds = (uintptr_t)&cmd };
	CHECK(drmCommandWriteRead(fd, DRM_MSM_GEM_SUBMIT, &sub, sizeof(sub)) == 0 && sub.fence == 1);
	/* a deadline as freedreno-darwin.patch makes it */
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC_RAW, &t);
	struct drm_msm_wait_fence w = { .fence = sub.fence, .timeout = { t.tv_sec + 1, t.tv_nsec } };
	CHECK(drmCommandWrite(fd, DRM_MSM_WAIT_FENCE, &w, sizeof(w)) == 0 && fence[0] == 1);

	struct drm_gem_close gc = { .handle = h };
	CHECK(drmIoctl(fd, DRM_IOCTL_GEM_CLOSE, &gc) == 0 && freed == 1 && surf.refs == 0);
	uint32_t so;
	int sfd;
	CHECK(drmSyncobjCreate(fd, 0, &so) != 0 && drmSyncobjHandleToFD(fd, 1, &sfd) != 0);
	printf("test_redwood_drm: %s\n", failures ? "FAILED" : "all passed");
	return failures != 0;
}
