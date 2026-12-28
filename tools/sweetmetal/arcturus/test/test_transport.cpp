// Host test: Arcturus's own Gpu class (src/gpu.cpp) over sweet_transport.cpp, a fake SweetGPU and a stub IOSurface.
#include <cerrno>
#include <cstdio>
#include <cstring>

#include <sys/mman.h>

#include "arcturus-engine/gpu.hpp"

extern "C" {
#include <IOSurface/IOSurfaceRef.h>
#include "sweet/sweetdrm.h"
}

using namespace arcturus::engine;

// (command.cpp's; it needs the whole engine)
namespace arcturus::engine { void forgetSurfaceBuffers(const Gpu *) {} }

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

extern "C" {
struct stub_surface { uint32_t id; int refs; size_t planes; uint32_t px[64 * 64]; };
static stub_surface plain = { 77, 0, 0, {} }, video = { 78, 0, 2, {} };
IOSurfaceRef IOSurfaceLookup(IOSurfaceID id)
{
	stub_surface *s = id == 77 ? &plain : id == 78 ? &video : nullptr;
	if (s) { s->refs++; }
	return s;
}
IOSurfaceID IOSurfaceGetID(IOSurfaceRef s) { return s->id; }
void *IOSurfaceGetBaseAddress(IOSurfaceRef s) { return s->px; }
void *IOSurfaceGetBaseAddressOfPlane(IOSurfaceRef s, size_t p) { return reinterpret_cast<char *>(s->px) + 128 + p * 4096; }
size_t IOSurfaceGetBytesPerRowOfPlane(IOSurfaceRef, size_t) { return 64; }
size_t IOSurfaceGetAllocSize(IOSurfaceRef s) { return sizeof(s->px); }
size_t IOSurfaceGetBytesPerRow(IOSurfaceRef) { return 256; }
size_t IOSurfaceGetWidth(IOSurfaceRef) { return 64; }
size_t IOSurfaceGetHeight(IOSurfaceRef) { return 64; }
uint32_t IOSurfaceGetPixelFormat(IOSurfaceRef) { return 0x42475241; }
size_t IOSurfaceGetPlaneCount(IOSurfaceRef s) { return s->planes; }
void CFRelease(const void *s) { static_cast<stub_surface *>(const_cast<void *>(s))->refs--; }

static uint32_t fence[1024], seqno, freed, next = 1, ibs, calls;
static int hang;
static int f_open(struct sweetdrm_info *i)
{
	*i = {};
	i->chip_id = 0x06010900;
	i->gmem_size = 0x80000;
	i->window_base = i->window_size = 1ull << 32;
	i->fence = fence;
	i->client_clean = 1;
	return 0;
}
static int f_new(uint64_t size, uint32_t *h, uint64_t *va, void **cpu)
{
	*cpu = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	*h = next++;
	*va = (1ull << 32) + *h * 0x1000000ull;
	return 0;
}
static int f_import(uint32_t, uint32_t *h, uint64_t *va, uint64_t *size)
{
	*h = next++;
	*va = (1ull << 32) + *h * 0x1000000ull;
	*size = 0x4000;
	return 0;
}
static int f_free(uint32_t) { freed++; return 0; }
static int f_submit(const struct sweetdrm_ib *, uint32_t n, uint32_t, uint32_t *seq)
{
	ibs += n;
	calls++;
	*seq = ++seqno;
	return 0;
}
static int f_wait(uint32_t s, uint32_t) { if (hang) { return hang; } fence[0] = s; return 0; }
extern const struct sweetdrm_backend sweetdrm_iokit_backend;
const struct sweetdrm_backend sweetdrm_iokit_backend = { f_open, f_new, f_import, f_free, f_submit, f_wait, nullptr };
}

int main()
{
	sweetdrm_set_backend(&sweetdrm_iokit_backend);
	std::string why;
	auto t = openKernelGpu(&why);
	CHECK(t != nullptr);
	if (!t) { return 1; }
	CHECK(t->call(0x7a, nullptr, 0) == ENOSYS);
	{
		Gpu gpu(std::move(t));
		CHECK(gpu.chipId() == 0x06010900);
		CHECK(gpu.faults() == 0);
		int e = 0;
		std::unique_ptr<Bo> bo = gpu.newBo(0x4000, kBoWriteCombined, &e, true, nullptr);
		CHECK(e == 0 && bo && bo->cpu() != nullptr && bo->gpuAddress() >= 1ull << 32);
		uint32_t q = 0, f = 0;
		CHECK(gpu.newQueue(0, &q) == 0 && q != 0);
		// more runs than one SweetGPU submit takes
		std::vector<std::pair<uint32_t, uint32_t>> runs(20, { 0, 4 });
		SurfaceInfo si;
		std::unique_ptr<Bo> sb = gpu.surfaceBo(77, &si, &e);
		CHECK(e == 0 && sb && sb->cpu() == plain.px && si.rowBytes == 256 && si.planes == 1 && si.offset == 0 && plain.refs == 1);
		CHECK(gpu.submit(q, *bo, runs, { { sb.get(), true } }, &f) == 0 && ibs == 20 && calls == 2 && f == seqno);
		CHECK(gpu.wait(q, f, 1000000000) == 0 && fence[0] == f);
		hang = EIO;
		CHECK(gpu.wait(q, f, 1000000) == EIO);
		hang = ETIMEDOUT;
		CHECK(gpu.wait(q, f, 1000000) == ETIMEDOUT);
		hang = 0;
		sb.reset();
		CHECK(freed == 1 && plain.refs == 0);
		CHECK(gpu.surfaceBo(5, &si, &e) == nullptr && e == ENOENT);
		sb = gpu.surfaceBo(78, &si, &e);
		CHECK(sb && si.planes == 2 && si.offset == 128 && si.rowBytes == 64);
		sb.reset();
		CHECK(video.refs == 0);
		gpu.closeQueue(q);
		bo.reset();
	}
	CHECK(freed == 3);
	printf("test_transport: %s\n", failures ? "FAILED" : "all passed");
	return failures != 0;
}
