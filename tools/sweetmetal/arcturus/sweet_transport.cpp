// Arcturus's kernel side on SweetGPU, in place of its src/iokit_transport.cpp. Arcturus makes Linux msm requests of a
// HakiosGPU user client; here they go to sweetdrm (tools/sweetgl/sweetdrm, through ../drm/redwood_drm.c), which answers
// the same requests over our SweetGPU user client, so the kernel needs no second interface.
//
// Arcturus expects write-combined buffers. Ours are cached: sweetdrm cleans a submit's buffers before it and the kernel
// cleans and invalidates after a wait. Every Arcturus command buffer is waited for (CommandQueue's waiter), so that holds.
#include <cerrno>
#include <cstdint>
#include <ctime>

#include <sys/mman.h>
#include <unistd.h>

#include "arcturus-engine/gpu.hpp"

#include "xf86drm.h"
extern "C" {
#include <IOSurface/IOSurfaceRef.h>
}

namespace arcturus::engine {

namespace {

// 0, or the errno of a call that gives -1 or -errno and sets errno
int errorOf(int r) { return r == 0 ? 0 : errno != 0 ? errno : EIO; }

class SweetGpu : public Transport {
public:
    explicit SweetGpu(int fd) : fd_(fd) {}
    ~SweetGpu() override { close(fd_); }

    int call(uint32_t request, void* data, size_t size) override {
        errno = 0;
        if (request == kGemClose) {
            return errorOf(drmIoctl(fd_, DRM_IOCTL_GEM_CLOSE, data));
        }
        if (request == kHakiosSurface) {
            return surface(static_cast<HakiosSurface*>(data));
        }
        if (request < DRM_COMMAND_BASE || request > kSubmitQueueClose) {
            return ENOSYS;   // (0x7a: hakios's boot progress bar)
        }
        return errorOf(drmCommandWriteRead(fd_, request - DRM_COMMAND_BASE, data, size));
    }

    void* map(uint32_t handle, uint64_t size) override {
        void* p = redwood_drm_map(fd_, handle, size);
        return p == MAP_FAILED ? nullptr : p;
    }

    void unmap(uint32_t handle, void* address) override { redwood_drm_unmap(fd_, handle, address); }

    int64_t nowNs() override {
        // the clock redwood_drm.c has sweetdrm compare deadlines with
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC_RAW, &t);
        return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
    }

private:
    int surface(HakiosSurface* r) {
        IOSurfaceRef s = IOSurfaceLookup(r->surface);
        if (s == nullptr) {
            return ENOENT;
        }
        const size_t planes = IOSurfaceGetPlaneCount(s);
        r->size = IOSurfaceGetAllocSize(s);
        r->offset = 0;
        r->rowBytes = uint32_t(IOSurfaceGetBytesPerRow(s));
        if (planes > 1) {
            // the first plane, as veux's kernel answers
            r->offset = uint32_t(uintptr_t(IOSurfaceGetBaseAddressOfPlane(s, 0)) - uintptr_t(IOSurfaceGetBaseAddress(s)));
            r->rowBytes = uint32_t(IOSurfaceGetBytesPerRowOfPlane(s, 0));
        }
        r->width = uint32_t(IOSurfaceGetWidth(s));
        r->height = uint32_t(IOSurfaceGetHeight(s));
        r->pixelFormat = uint32_t(IOSurfaceGetPixelFormat(s));
        r->planes = planes != 0 ? uint32_t(planes) : 1;
        CFRelease(s);
        if (r->handle == kHakiosDescribe) {
            r->handle = 0;
            return 0;
        }
        // (a new handle at each call; Arcturus keeps one buffer a surface by its ID and closes each handle once)
        errno = 0;
        return errorOf(drmPrimeFDToHandle(fd_, int(r->surface), &r->handle));
    }

    int fd_;
};

}  // namespace

std::unique_ptr<Transport> openKernelGpu(std::string* why) {
    int fd = drmOpenWithType("msm", nullptr, DRM_NODE_RENDER);
    if (fd < 0) {
        *why = "SweetGPU would not open: error " + std::to_string(-fd);
        return nullptr;
    }
    return std::unique_ptr<Transport>(new SweetGpu(fd));
}

}  // namespace arcturus::engine
