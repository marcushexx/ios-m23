/*
 * What RedwoodMetal's Mesa (25.0.7, freedreno) takes from libdrm, on sweetdrm.
 * Replaces the donor's src/redwood-drm/xf86drm.h, whose redwood_drm_* names and
 * struct the donor's freedreno-darwin.patch calls (MIT, OOSEX GANG).
 */
#ifndef SWEETMETAL_XF86DRM_H
#define SWEETMETAL_XF86DRM_H

#include <fcntl.h>

#include "sweet/xf86drm.h"

#ifdef __cplusplus
extern "C" {
#endif

int drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle);
int drmSyncobjHandleToFD(int fd, uint32_t handle, int *obj_fd);

/* A BO's memory in this process */
void *redwood_drm_map(int fd, uint32_t handle, uint64_t size);
void redwood_drm_unmap(int fd, uint32_t handle, void *address);

/* What an IOSurface would be as a BO; the import itself is drmPrimeFDToHandle() with its ID */
struct redwood_drm_surface {
	uint32_t surface;
	uint32_t handle;
	uint64_t size;
	uint32_t offset, row_bytes;
	uint32_t width, height, pixel_format, planes;
};
int redwood_drm_surface(int fd, struct redwood_drm_surface *surface);

#ifdef __cplusplus
}
#endif

#endif
