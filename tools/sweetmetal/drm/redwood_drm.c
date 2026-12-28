/*
 * The kernel side of RedwoodMetal's Mesa on SweetGPU: sweetdrm (tools/sweetgl,
 * the layer our OpenGL uses), compiled into this file because the donor's
 * meson patch builds one source file here, and the donor's redwood_drm_* calls
 * on top of it.
 *
 * The donor's kernel gives write-combined buffers. Ours are cached: sweetdrm
 * cleans a submit's buffers before it and the kernel invalidates them after a
 * wait, so the plug-in, which does no cache maintenance, needs none here.
 */
#include <time.h>
/* freedreno-darwin.patch makes Mesa's deadlines from this clock; sweetdrm compares with its own */
#undef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC CLOCK_MONOTONIC_RAW

#include "xf86drm.h"

int sweetdrm_no_prime(int fd, int prime_fd, uint32_t *handle);
#define drmPrimeFDToHandle sweetdrm_no_prime
#include "sweet/sweetdrm.c"
#undef drmPrimeFDToHandle

#include <IOSurface/IOSurfaceRef.h>

/* Set before the plug-in reads the boot-arg sweetmetal_fddebug, which wins */
__attribute__((constructor)) static void
sweetmetal_defaults(void)
{
	setenv("FD_MESA_DEBUG", "nogmem,noubwc,inorder", 0);
}

/*
 * Imported surfaces, each kept (and with it its mapping in this process) until
 * sweetdrm says the import is closed.
 */
#define KEPT_MAX 512
static pthread_mutex_t kept_lock = PTHREAD_MUTEX_INITIALIZER;
static IOSurfaceRef kept[KEPT_MAX];

static void
kept_closed(uint32_t id)
{
	IOSurfaceRef gone = NULL;
	pthread_mutex_lock(&kept_lock);
	for (unsigned i = 0; i < KEPT_MAX && gone == NULL; i++) {
		if (kept[i] != NULL && IOSurfaceGetID(kept[i]) == id) {
			gone = kept[i];
			kept[i] = NULL;
		}
	}
	pthread_mutex_unlock(&kept_lock);
	if (gone != NULL) {
		CFRelease(gone);
	}
}

static void
kept_install(void)
{
	static const struct sweetdrm_surface_hooks closed_only = { .closed = kept_closed };
	sweetdrm_set_surface_hooks(&closed_only);
}

int
drmPrimeFDToHandle(int fd, int surface, uint32_t *handle)
{
	static pthread_once_t once = PTHREAD_ONCE_INIT;

	*handle = 0;
	pthread_once(&once, kept_install);
	IOSurfaceRef s = IOSurfaceLookup((IOSurfaceID)surface);
	if (s == NULL) {
		errno = ENOENT;
		return -1;
	}
	pthread_mutex_lock(&kept_lock);
	unsigned i = 0;
	while (i < KEPT_MAX && kept[i] != NULL) {
		i++;
	}
	if (i < KEPT_MAX) {
		kept[i] = s;
	}
	pthread_mutex_unlock(&kept_lock);
	if (i == KEPT_MAX) {
		CFRelease(s);
		errno = ENOMEM;
		return -1;
	}
	uint64_t size = 0;
	int e = sweetdrm_import_iosurface(fd, (uint32_t)surface, IOSurfaceGetBaseAddress(s), handle, &size);
	if (e != 0) {
		kept_closed((uint32_t)surface);
		errno = -e;
		return -1;
	}
	return 0;
}

int
redwood_drm_surface(int fd, struct redwood_drm_surface *out)
{
	(void)fd;
	IOSurfaceRef s = IOSurfaceLookup((IOSurfaceID)out->surface);
	if (s == NULL) {
		errno = ENOENT;
		return -1;
	}
	out->handle = 0;
	out->size = IOSurfaceGetAllocSize(s);
	out->offset = 0;
	out->row_bytes = (uint32_t)IOSurfaceGetBytesPerRow(s);
	out->width = (uint32_t)IOSurfaceGetWidth(s);
	out->height = (uint32_t)IOSurfaceGetHeight(s);
	out->pixel_format = (uint32_t)IOSurfaceGetPixelFormat(s);
	out->planes = (uint32_t)IOSurfaceGetPlaneCount(s);
	CFRelease(s);
	return 0;
}

void *
redwood_drm_map(int fd, uint32_t handle, uint64_t size)
{
	struct drm_msm_gem_info info = { .handle = handle, .info = MSM_INFO_GET_OFFSET };
	int e = drmCommandWriteRead(fd, DRM_MSM_GEM_INFO, &info, sizeof(info));
	if (e != 0) {
		errno = -e;
		return MAP_FAILED;
	}
	return sweetdrm_mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)info.value);
}

void
redwood_drm_unmap(int fd, uint32_t handle, void *address)
{
	(void)fd;
	(void)handle;
	(void)address;          /* mapped until GEM_CLOSE */
}

int
drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle)
{
	(void)fd;
	(void)flags;
	*handle = 0;
	return fail(ENOSYS);
}

int
drmSyncobjHandleToFD(int fd, uint32_t handle, int *obj_fd)
{
	(void)fd;
	(void)handle;
	*obj_fd = -1;
	return fail(ENOSYS);
}

#if defined(__APPLE__) && !defined(SWEETMETAL_HOST_TEST)
#include "sweet/sweetdrm_iokit.c"
#endif
