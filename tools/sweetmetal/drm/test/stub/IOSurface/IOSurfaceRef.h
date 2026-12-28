/* Just enough IOSurface for test_redwood_drm.c on a host without it */
#include <stddef.h>
#include <stdint.h>
typedef struct stub_surface *IOSurfaceRef;
typedef uint32_t IOSurfaceID;
IOSurfaceRef IOSurfaceLookup(IOSurfaceID id);
IOSurfaceID IOSurfaceGetID(IOSurfaceRef s);
void *IOSurfaceGetBaseAddress(IOSurfaceRef s);
size_t IOSurfaceGetAllocSize(IOSurfaceRef s);
size_t IOSurfaceGetBytesPerRow(IOSurfaceRef s);
size_t IOSurfaceGetWidth(IOSurfaceRef s);
size_t IOSurfaceGetHeight(IOSurfaceRef s);
uint32_t IOSurfaceGetPixelFormat(IOSurfaceRef s);
size_t IOSurfaceGetPlaneCount(IOSurfaceRef s);
void *IOSurfaceGetBaseAddressOfPlane(IOSurfaceRef s, size_t plane);
size_t IOSurfaceGetBytesPerRowOfPlane(IOSurfaceRef s, size_t plane);
void CFRelease(const void *s);
