/**
 * @file    gpu/d3d/hooks/state.cpp
 * @brief   N&B's D3D state calls, hooked with the native ports (d3d_native.h).
 *
 * The render and sampler state setters are the ones N&B's state tables name
 * (D3D::InitializeApiState puts them into every device's dispatch table,
 * which the game's inline SetRenderState / SetSamplerState call through).
 * The rest are D3DDevice_Set* and the CDevice internals that write the ring.
 */
#include "renut_engine/gpu/ssasr_host50.h"  // ssasr-nx (2026-11-26, batch 4)
#include <rex/latched_switch.h>  // port 459
#include <cstring>

#include <rex/hook.h>

#include "renut_engine/gpu/banjo_renut_select.h"
#include <rex/types.h>

#include "renut_engine/gpu/d3d/d3d_native.h"
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"  // blur-nx (2026-11-10, port 76; its key 213): OcclusionQueriesOn
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/surfaces.h"  // blur-nx (2026-11-10, port 76; its key 215): NoteSurfaceHeader
#include "renut_engine/gpu/backend/queued.h"  // dmc_devil-nx: FlushDeferredVertices (D3DDevice_EndIndexedVertices_hook)
// Port 395 (Gears-NX): real occlusion queries (renut_occlusion_real)
#include "renut_engine/gpu/backend/backend.h"
#include "renut_engine/gpu/banjo_renut_record.h"  // record::ReportCounter
#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/guest/command_buffers.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <plume_render_interface.h>
#if defined(PLUME_DEKO3D)
#include <plume_deko3d.h>
#endif
#include <algorithm>
#include <bit>
#include <chrono>

#include <rex/cvar.h>

// katamari-nx (2026-11-24, the collection screen's columns 2 and 4): the game's viewport and scissor calls as given,
// and what the device holds after each, for a short window.
REXCVAR_DEFINE_INT32(katamari_diag_viewport_log_s, 0, "Katamari/Debug",
                     "Diagnostic: this many seconds after the first SetViewport, log the next "
                     "katamari_diag_viewport_log_count SetViewport / SetScissorRect calls with their arguments and the "
                     "device's viewport and window scissor after each ([vplog]; 0 = off)");
REXCVAR_DEFINE_INT32(katamari_diag_viewport_log_count, 400, "Katamari/Debug",
                     "Diagnostic: how many calls katamari_diag_viewport_log_s logs");
// dmc_devil-nx (527367bb, its D3DDevice_EndVertices_hook; BUGLOG DMC-02): see D3DDevice_EndIndexedVertices_hook.
REXCVAR_DEFINE_BOOL(dmc_end_vertices_flush, true, "Banjo/Enhancements",
                    "dmc_devil-nx: the end of a Begin*Vertices draw (EndIndexedVertices, or XDK 21119's called "
                    "EndVertices, where a port binds the same body) queues the device's deferred draw at once, with "
                    "its vertices and indices as the game has written them, as an ordinary draw is queued at its call "
                    "(on the 360 the inline data is complete in the ring at End). Exact: the device's next hook "
                    "copied the same bytes. "
                    "Inert until a port binds the hook. false: the ring pointer restored only, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

using namespace renut::gpu;

namespace {

// Whether this call is in katamari_diag_viewport_log_s's window (game thread only): from that second for 15 s, calls
// that pass 'wanted' (the full-screen ones are thousands a frame), at most katamari_diag_viewport_log_count.
bool ViewportLogOn(bool wanted = true) {
  static const int32_t at = REXCVAR_GET(katamari_diag_viewport_log_s);
  if (at <= 0) [[likely]]
    return false;
  static const auto start = std::chrono::steady_clock::now();
  static int32_t left = REXCVAR_GET(katamari_diag_viewport_log_count);
  const auto since = std::chrono::steady_clock::now() - start;
  if (!wanted || left <= 0 || since < std::chrono::seconds(at) || since > std::chrono::seconds(at + 15))
    return false;
  --left;
  return true;
}

void ViewportLogAfter(const char *what, u32 device) {
  const native::Device d = native::DeviceAt(device);
  if (!d)
    return;
  const auto f = [&](u32 o) { return std::bit_cast<float>(d.W(o)); };
  const u32 tl = d.W(native::off::WindowScissorTL), br = d.W(native::off::WindowScissorBR);
  RGPU_INFO("[vplog]   after {}: viewport {} {} {} {} | scissor rect {} {} {} {} test {} | window {},{} - {},{} | "
            "vport x {} + {} y {} + {}",
            what, f(0x3218), f(0x321C), f(0x3220), f(0x3224), i32(d.W(0x3234)), i32(d.W(0x3238)), i32(d.W(0x323C)),
            i32(d.W(0x3240)), d.W(0x2F00), tl & 0x7FFF, (tl >> 16) & 0x7FFF, br & 0x7FFF, (br >> 16) & 0x7FFF,
            f(0x2908), f(0x290C), f(0x2910), f(0x2914));
}

template <u32 State>
void SetRenderStateHook(u32 device, u32 value) {
  if (::ssasr::host50::On(11)) {  // ssasr-nx (2026-11-26, batch 4 #11): the state's function at compile time
    native::SetRenderStateFixed<State>(native::DeviceAt(device), value);
    return;
  }
  native::SetRenderState(native::DeviceAt(device), State, value);
}

template <u32 State>
void SetSamplerStateHook(u32 device, u32 sampler, u32 value) {
  if (::ssasr::host50::On(10)) {  // ssasr-nx (2026-11-26, batch 4 #10)
    native::SetSamplerStateFixed<State>(native::DeviceAt(device), sampler, value);
    return;
  }
  native::SetSamplerState(native::DeviceAt(device), sampler, State, value);
}

template <u32 State>
u32 GetRenderStateHook(u32 device) {
  return native::GetRenderState(native::DeviceAt(device), State);
}

template <u32 State>
u32 GetSamplerStateHook(u32 device, u32 sampler) {
  return native::GetSamplerState(native::DeviceAt(device), sampler, State);
}

// The device's AddRef of a resource it hands out (D3DResource_AddRef,
// resource.cpp).
u32 AddRefResource(u32 resource) {
  return native::AddRefResource(resource);
}

// D3DSurface *GetRenderTarget(D3DDevice*, DWORD Index) [0x82636ED0]
u32 D3DDevice_GetRenderTarget_hook(u32 device, u32 index) {
  const native::Device d = native::DeviceAt(device);
  const u32 surface = d && index < 4 ? d.W(native::off::RenderTargets + index * 4) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DSurface *GetDepthStencilSurface(D3DDevice*) [0x82636F10]
u32 D3DDevice_GetDepthStencilSurface_hook(u32 device) {
  const native::Device d = native::DeviceAt(device);
  const u32 surface = d ? d.W(native::off::DepthStencil) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DVertexBuffer *GetStreamSource(D3DDevice*, UINT StreamNumber,
//     UINT *pOffsetInBytes, UINT *pStride) [0x82636E40]: the offset is the
// stream's fetch constant address less the buffer's.
u32 D3DDevice_GetStreamSource_hook(u32 device, u32 stream, mapped_u32 offset, mapped_u32 stride) {
  const native::Device d = native::DeviceAt(device);
  if (!d || stream >= 16)
    return 0;
  const u32 buffer = d.W(native::off::StreamSources + stream * 4);
  u32 bytes = 0;
  if (buffer) {
    const u32 fetch = d.W(native::off::TextureFetch + (95 - stream) * 8);
    bytes = fetch - native::GpuAddress(GuestPtr<const be_u32>(buffer)[6]);
    AddRefResource(buffer);
  }
  if (offset)
    *offset = bytes;
  if (stride)
    *stride = u32(d.B(native::off::StreamStrides + stream)) << 2;
  return buffer;
}

// void D3DDevice_GetViewport(D3DDevice*, D3DVIEWPORT9*) [0x82244B18]
void D3DDevice_GetViewport_hook(u32 device, mapped_u32 viewport) {
  const native::Device d = native::DeviceAt(device);
  if (!d || !viewport)
    return;
  for (u32 i = 0; i < 4; ++i)  // fctidz, the low word
    viewport[i] = u32(native::TruncateToI64(d.F(d3d::kDeviceOffsetViewport + i * 4)));  // dmc_devil-nx: d3d.h's (katamari-nx: 0x3170->0x3160)
  viewport[4] = d.W(d3d::kDeviceOffsetViewport + 16);  // min z, 0x3170 (katamari-nx: 0x3180->0x3170)
  viewport[5] = d.W(d3d::kDeviceOffsetViewport + 20);  // max z, 0x3174 (katamari-nx: 0x3184->0x3174)
}

// void D3DDevice_SetClipPlane(D3DDevice*, DWORD Index, const float *pPlane) [0x826370E8]
void D3DDevice_SetClipPlane_hook(u32 device, u32 index, mapped_u32 plane) {
  native::Device d = native::DeviceAt(device);
  if (!d || !plane || index >= 6)
    return;
  for (u32 i = 0; i < 4; ++i)
    d.SetW(0x2820 + index * 16 + i * 4, plane[i]);
  d.Dirty(4, u64(1) << (54 - index));
}

// void D3DDevice_SetVertexFetchConstant(D3DDevice*, UINT VertexFetchRegister,
//     D3DVertexBuffer*, UINT Offset) [0x82637138]: a vertex fetch slot of the
// 3 in a fetch constant, made a vertex fetch constant first.
void D3DDevice_SetVertexFetchConstant_hook(u32 device, u32 reg, u32 vertex_buffer, u32 offset) {
  native::Device d = native::DeviceAt(device);
  const auto *vb = vertex_buffer ? GuestPtr<const be_u32>(vertex_buffer) : nullptr;
  if (!d || !vb || reg > 0x5F)
    return;
  const u32 slot = (0x5F - reg) / 3;
  const u32 part = (0x5F - reg) - slot * 3;
  const u32 constant = native::off::TextureFetch + slot * 24;
  const u32 type = d.W(constant) & 3;
  if (type == 0 || type == 2)
    std::memset(d.bytes + constant, 0, 24);
  d.TouchRange(constant, 24);  // banjo-nx (2026-10-26, banjo_renut_tags)
  d.SetW(constant, native::Insert(d.W(constant), 1, 0, 2));
  d.Dirty(3, u64(1) << (31 - slot));
  d.SetW(constant + part * 8, native::GpuAddress(u32(vb[6]) + offset));
  d.SetW(constant + part * 8 + 4, native::Insert(u32(vb[7]) - offset, 1, 28, 2));
}

// The boolean and integer shader constants (D3DDevice_Set{Vertex,Pixel}
// ShaderConstant{B,I}): bits from 0x2780 (vertex) / 0x2790 (pixel), a word
// of x, y, z bytes each from 0x27A0 / 0x27E0.
void SetShaderConstantsB(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data)
    return;
  for (u32 i = 0; i < count; ++i, ++start) {
    const u32 word = base + (start >> 5) * 4;
    const u32 bit = 1u << (start & 31);
    d.SetW(word, (d.W(word) & ~bit) | ((u32(data[i]) & 1) << (start & 31)));
  }
  d.Dirty(4, u64(1) << 56);
}

void SetShaderConstantsI(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data)
    return;
  for (u32 i = 0; i < count; ++i) {
    const u32 x = u32(data[i * 4]) & 0xFF, y = u32(data[i * 4 + 1]) & 0xFF;
    const u32 z = u32(data[i * 4 + 2]) & 0xFF;
    d.SetW(base + (start + i) * 4, (z << 16) | (y << 8) | x);
  }
  d.Dirty(4, u64(1) << 56);
}

// void D3DDevice_SetVertexShaderConstantB(D3DDevice*, UINT StartRegister,
//     const BOOL*, UINT BoolCount) [0x821F0B40], and the others alike.
void D3DDevice_SetVertexShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2780, start, data, count);
}
void D3DDevice_SetPixelShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2790, start, data, count);
}
void D3DDevice_SetVertexShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27A0, start, data, count);
}
void D3DDevice_SetPixelShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27E0, start, data, count);
}

// majistic-nx: void D3DDevice_GpuLoadShaderConstantF(D3DDevice*, DWORD Stage,
//     DWORD StartRegister, const void* pConstantData, DWORD Vector4fCount) [sub_82470510]:
// XDK 2.0.11164 emits PM4_LOAD_ALU_CONSTANT directly to the ring while the caller
// (sub_823C45C0) clears the corresponding m_Pending[0/1] bits beforehand. Under reNut
// nothing reads the ring, so mirror the float constants into m_Constants and re-mark
// their dirty groups in m_Pending[0/1].
void D3DDevice_GpuLoadShaderConstantF_hook(u32 device, u32 stage, u32 start_reg, u32 data_va, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || stage > 1 || start_reg >= 256)
    return;
  if (!count) {
    static bool warned_zero = false;
    if (!warned_zero) {
      warned_zero = true;
      RGPU_WARN("[majin] D3DDevice_GpuLoadShaderConstantF called with count=0 (stage={}, start={})", stage, start_reg);
    }
    return;
  }
  const auto *src = data_va ? GuestPtr<const u8>(data_va) : nullptr;
  if (!src)
    return;
  const u32 clamped = std::min(count, 256u - start_reg);
  const u32 base = stage == 0
      ? u32(offsetof(d3d::Device, m_Constants) + offsetof(d3d::Constants, VertexShaderF))
      : u32(offsetof(d3d::Device, m_Constants) + offsetof(d3d::Constants, PixelShaderF));
  std::memcpy(d.bytes + base + start_reg * 16, src, size_t(clamped) * 16);
  const u32 first_group = start_reg / 4;
  const u32 last_group = (start_reg + clamped - 1) / 4;
  u64 mask = 0;
  for (u32 g = first_group; g <= last_group; ++g)
    mask |= u64(1) << (63 - g);
  d.Dirty(stage, mask);
}

// void D3DDevice_EndIndexedVertices(D3DDevice*) [0x8263ED90]: the inline end
// of BeginIndexedVertices, back to the ring pointer it saved.
// dmc_devil-nx (527367bb): XDK 21119 ends both Begin*Vertices forms with a called D3DDevice_EndVertices (DmC's
// sub_8253A390, "D3DDevice_EndVertices / EndIndexedVertices"); a port at such an XDK binds this body there:
//   BANJO_RENUT_HOOK(sub_<its address>, D3DDevice_EndIndexedVertices_hook);
// The saved ring pointer is d3d.h's kDeviceOffsetVerticesRingEnd (0x3474 here, the literal before), the one
// BeginVertices / BeginIndexedVertices store, so a port's remap of d3d.h moves both.
void D3DDevice_EndIndexedVertices_hook(u32 device) {
  native::Device d = native::DeviceAt(device);
  if (d)
    d.SetW(native::off::Ring, d.W(d3d::kDeviceOffsetVerticesRingEnd));  // katamari-nx: 0x3484->0x3474
  // dmc_devil-nx (dmc_end_vertices_flush): the draw's data is complete here; queued now rather than at the device's
  // next hook (the same bytes: the game writes a Begin*Vertices draw's data only between Begin and End).
  static std::atomic<int8_t> flush_latch{0};  // port 459: latched without a guard
  const bool flush = ::rex::LatchedFlag(flush_latch, [&] { return bool(REXCVAR_GET(dmc_end_vertices_flush)); });
  if (flush && d)
    FlushDeferredVertices(device);
}

// void D3DDevice_SetTexture(D3DDevice*, DWORD Sampler, D3DBaseTexture*,
//     UINT64 PendingMask3) [0x821FE558]; the mask is the sampler's fetch
// constant bit, which the port derives from Sampler.
void D3DDevice_SetTexture_hook(u32 device, u32 sampler, u32 texture) {
  namespace h50 = ::ssasr::host50;
  if (h50::CensusOn()) [[unlikely]] {  // ssasr-nx (2026-11-26, batch 4 #50, #8): its time, and whether it changed anything
    const native::Device d = native::DeviceAt(device);
    const uint64_t before = d ? native::g_touch[d.slot].chunks : 0;
    if (d)
      native::g_touch[d.slot].chunks = 0;
    const uint64_t t0 = h50::Ticks();
    native::SetTexture(d, sampler, texture);
    h50::Add(h50::kTextureTicks, h50::Ticks() - t0);
    h50::Add(h50::kTextureCalls);
    if (d) {
      if (!native::g_touch[d.slot].chunks)
        h50::Add(h50::kTextureSame);
      native::g_touch[d.slot].chunks |= before;
    }
    return;
  }
  native::SetTexture(native::DeviceAt(device), sampler, texture);
}

// void D3DDevice_SetStreamSource(D3DDevice*, UINT StreamNumber, D3DVertexBuffer*,
//     UINT OffsetInBytes, UINT Stride, UINT64 PendingMask3) [0x821F9438]
void D3DDevice_SetStreamSource_hook(u32 device, u32 stream, u32 vertex_buffer, u32 offset,
                                    u32 stride) {
  namespace h50 = ::ssasr::host50;
  if (h50::CensusOn()) [[unlikely]] {  // ssasr-nx (2026-11-26, batch 4 #50, #12)
    const native::Device d = native::DeviceAt(device);
    const uint64_t before = d ? native::g_touch[d.slot].chunks : 0;
    if (d)
      native::g_touch[d.slot].chunks = 0;
    const uint64_t t0 = h50::Ticks();
    native::SetStreamSource(d, stream, vertex_buffer, offset, stride);
    h50::Add(h50::kStreamTicks, h50::Ticks() - t0);
    h50::Add(h50::kStreamCalls);
    if (d) {
      if (!native::g_touch[d.slot].chunks)
        h50::Add(h50::kStreamSame);
      native::g_touch[d.slot].chunks |= before;
    }
    return;
  }
  native::SetStreamSource(native::DeviceAt(device), stream, vertex_buffer, offset, stride);
}

// void D3DDevice_SetIndices(D3DDevice*, D3DIndexBuffer*) [0x821DE438]
void D3DDevice_SetIndices_hook(u32 device, u32 index_buffer) {
  native::SetIndices(native::DeviceAt(device), index_buffer);
}

// void D3DDevice_SetVertexDeclaration(D3DDevice*, D3DVertexDeclaration*) [0x821D5060]
void D3DDevice_SetVertexDeclaration_hook(u32 device, u32 declaration) {
  native::SetVertexDeclaration(native::DeviceAt(device), declaration);
}

// void D3DDevice_SetViewport(D3DDevice*, const D3DVIEWPORT9*) [0x821F2090]
void D3DDevice_SetViewport_hook(u32 device, u32 viewport) {
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  const auto *v = vplog ? GuestPtr<const be_u32>(viewport) : nullptr;
  if (v && ViewportLogOn(u32(v[2]) <= 300 || u32(v[3]) <= 300)) [[unlikely]] {
      RGPU_INFO("[vplog] SetViewport(struct {:08X}): {} {} {} {} z {} {}", viewport, u32(v[0]), u32(v[1]), u32(v[2]),
                u32(v[3]), std::bit_cast<float>(u32(v[4])), std::bit_cast<float>(u32(v[5])));
    native::SetViewport(native::DeviceAt(device), viewport);
    ViewportLogAfter("SetViewport", device);
    return;
  }
  native::SetViewport(native::DeviceAt(device), viewport);
}

// void D3D::SetViewport(D3DDevice*, float X, float Y, float Width, float Height,
//     float MinZ, float MaxZ) [0x821F2110]
void D3D_SetViewport_hook(u32 device, float x, float y, float width, float height, float min_z,
                          float max_z) {
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  if (vplog && ViewportLogOn(width <= 300.0f || height <= 300.0f)) [[unlikely]] {
    RGPU_INFO("[vplog] D3D::SetViewport(floats): {} {} {} {} z {} {}", x, y, width, height, min_z, max_z);
    native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
    ViewportLogAfter("D3D::SetViewport", device);
    return;
  }
  native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
}

// void D3DDevice_SetScissorRect(D3DDevice*, const RECT*) [0x821F2368]
void D3DDevice_SetScissorRect_hook(u32 device, mapped_u32 rect) {
  if (!rect)
    return;
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  const bool log = vplog && ViewportLogOn(!(u32(rect[0]) == 0 && u32(rect[1]) == 0 &&
                                            ((u32(rect[2]) == 65535 && u32(rect[3]) == 65535) ||
                                             (u32(rect[2]) == 1280 && u32(rect[3]) == 720))));
  if (log) [[unlikely]]
    RGPU_INFO("[vplog] SetScissorRect: {} {} {} {}", i32(u32(rect[0])), i32(u32(rect[1])), i32(u32(rect[2])),
              i32(u32(rect[3])));
  native::SetScissorRect(native::DeviceAt(device), i32(u32(rect[0])), i32(u32(rect[1])),
                         i32(u32(rect[2])), i32(u32(rect[3])));
  if (log) [[unlikely]]
    ViewportLogAfter("SetScissorRect", device);
}

// void D3D::SetSurfaceClip(CDevice*, int, int, int, int) [0x821F2460]: the
// window scissor and per-tile clip packets, nothing else.
void D3D_SetSurfaceClip_hook(u32 /*device*/, u32, u32, u32, u32) {}

// void D3DDevice_SetRenderTarget(D3DDevice*, DWORD Index, D3DSurface*) [0x82248BD0]
void D3DDevice_SetRenderTarget_hook(u32 device, u32 index, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetRenderTarget(native::DeviceAt(device), index, surface);
}

// void D3DDevice_SetDepthStencilSurface(D3DDevice*, D3DSurface*) [0x82248FB0]
void D3DDevice_SetDepthStencilSurface_hook(u32 device, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetDepthStencilSurface(native::DeviceAt(device), surface);
}

// void D3D::SetSurfaceInfo(CDevice*, D3DSurface*) [0x82248F20]
void D3D_SetSurfaceInfo_hook(u32 device, u32 surface) {
  native::SetSurfaceInfo(native::DeviceAt(device), surface);
}

// void D3DDevice_SetPredication(D3DDevice*, DWORD PredicationMask) [0x821F9A48]
void D3DDevice_SetPredication_hook(u32 device, u32 mask) {
  native::SetPredication(native::DeviceAt(device), mask);
}

// void D3DDevice_SetCommandBufferPredication(D3DDevice*, DWORD TilePredication,
//     DWORD RunPredication) [0x826411C0]
void D3DDevice_SetCommandBufferPredication_hook(u32 device, u32 tile_predication,
                                                u32 run_predication) {
  native::SetCommandBufferPredication(native::DeviceAt(device), tile_predication,
                                      run_predication);
}

// void D3DDevice_SetShaderGPRAllocation(D3DDevice*, DWORD Flags,
//     DWORD VertexShaderCount, DWORD PixelShaderCount) [0x821EFD38]
void D3DDevice_SetShaderGPRAllocation_hook(u32 device, u32 flags, u32 vertex_count,
                                           u32 pixel_count) {
  native::SetShaderGPRAllocation(native::DeviceAt(device), flags, vertex_count, pixel_count);
}

// void D3D::CleanupGprAllocationSetup(CDevice*) [0x82637208]
void D3D_CleanupGprAllocationSetup_hook(u32 device) {
  native::CleanupGprAllocationSetup(native::DeviceAt(device));
}

// void D3DDevice_SetScreenExtentQueryMode(D3DDevice*, D3DSCREENEXTENTQUERYMODE)
// [0x826414C0]
void D3DDevice_SetScreenExtentQueryMode_hook(u32 device, u32 mode) {
  native::SetScreenExtentQueryMode(native::DeviceAt(device), mode);
}

// void D3DDevice_UnsetAll(D3DDevice*) [0x82634C10]
void D3DDevice_UnsetAll_hook(u32 device) {
  native::UnsetAll(native::DeviceAt(device));
}

// void D3D::ResetAllState(CDevice*, BOOL) [0x82255C98]
void D3D_ResetAllState_hook(u32 device, u32 /*skip_packets*/) {
  native::ResetAllState(native::DeviceAt(device));
}

// void D3D::InvalidateConstants(D3DDevice*) [0x82634B90]
void D3D_InvalidateConstants_hook(u32 device) {
  native::InvalidateConstants(native::DeviceAt(device));
}

// void D3DDevice_BlockUntilIdle(D3DDevice*) [0x82640010] (IDA: the second
// D3D::InvalidateConstants): waits for the device's current fence (N&B calls
// it before releasing a device).
void D3DDevice_BlockUntilIdle_hook(u32 device) {
  native::InvalidateConstantsAndWait(native::DeviceAt(device));
}

} // namespace

// blur-nx (2026-11-10/11, port 76; its key 213: blur_renut_occlusion_queries): D3DQuery_GetData's answer. Renut runs no
// GPU packets, so the counts an occlusion query waits for never come: under Renut, Issue(END) leaves the sample blocks
// as they were (zeros, then whatever the memory held) and GetData said "not ready" to every query for ever, so whatever
// a game hides by a query was never drawn (Blur's light glows, the tail lights' red glow). AnswerOcclusionQuery, called
// before the game's own GetData runs, writes into every block of an issued occlusion query what the reference's GPU
// writes at the ZPASS event (the SDK's command_processor.cpp, ExecutePacketType3_EVENT_WRITE_ZPD): the block zeroed,
// Total_A and ZPass_A = 1000 samples passed (little-endian, as the GPU writes them), and clears the issue's fence word,
// which GetData compares with the GPU's read pointer: the counts are in.
// The query object as XDK 2.0.11164's GetData reads it (blur-nx, sub_8224CD70; D3DQuery_Issue is sub_8224CAE8, the two
// functions holding the 0xFFFFFEED sentinel): type 9 (occlusion) at +4, issued (bit 0x40) in the byte at +20, the fence
// at +24, up to 30 sample-block pointers from +28 and their number at +148, 64-byte blocks (END counts at +0, BEGIN at
// +32). A game at another XDK checks its own GetData against this before it registers it.
// Not hooked in the base: Beautiful Katamari's XDK 2.0.5632 image links no D3DQuery_Issue / GetData (no instruction or
// data word of it holds 0xFFFFFEED). A game whose image has GetData adds RENUT_D3DQUERY_GETDATA_HOOK(sub_<address>) to
// the hook list below (or calls AnswerOcclusionQuery from a GetData hook of its own), and runs post-codegen again
// (tools/post_codegen.py: direct_calls.py --redo) so GetData's callers go through the hooked entry.
namespace renut::gpu::native {
namespace {
constexpr u32 kQueryFakeSamples = 1000;  // the SDK's query_occlusion_fake_sample_count
u32 QueryBe(const u8 *p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | u32(p[3]); }
void QueryLe(u8 *p, u32 v) {
  p[0] = u8(v);
  p[1] = u8(v >> 8);
  p[2] = u8(v >> 16);
  p[3] = u8(v >> 24);
}
}  // namespace

// blur-nx (2026-11-11, port 76; its key 213): a query block's physical address as the game's GetData forms it from a
// pointer at query +28: (p & 0x1FFFFFFF) + (((p >> 20) + 0x200) & 0x1000), read through the 0xC0000000 mapping. A
// pointer in the 0xE0000000 range (Blur's blocks: E6D8DFC0) is a page further on (the console's 4 KB offset of that
// range). Answers written at the pointer's own page were never read: GetData read the sentinel there and said not ready.
u32 QueryBlockPhysical(u32 p) { return (p & 0x1FFFFFFFu) + ((((p >> 20) + 0x200u) & 0x1000u)); }

// Port 395 (Gears-NX, StevensND/Gears-NX 1.0.0, 2026-11-20; renut_occlusion_real, off): real occlusion queries. A game
// that culls by occlusion queries (Gears' UE3 culls nearly everything it draws by them) read "1000 samples passed" for
// every one, so nothing behind a wall was ever culled. With this on (deko3d), the game's D3DQuery_Issue (a port's
// RENUT_D3DQUERY_ISSUE_HOOK) puts a samples-passed report of the GPU (DkCounter_SamplesPassed) into the render
// thread's stream at BEGIN and END, in order with the draws, into a ring of report pairs; AnswerOcclusionQuery (the
// port's RENUT_D3DQUERY_GETDATA_HOOK, blur_renut_occlusion_queries on) answers END minus BEGIN once the GPU has written
// both (each report's timestamp word, zeroed when its pair is handed out, no longer 0), and 1000 until then, as before:
// never a wait (UE3 spins on GetData until it is ready, so a query the GPU has not run yet reads visible instead of
// stalling the game on the GPU). Gears' console: 442,000 -> 317,000-335,000 draws a 10 s, GPU 28.5 -> 24.1 ms, render
// thread 23.2 -> 16.4 ms, 23 -> 26-27 fps; a picture change only in that culled primitives are not drawn, as on the 360.
// The query object's layout (the type at +4, the issued state, the fence, the blocks and their count) is the XDK's:
// this file's is Blur's XDK; Gears' 2.0.3529 had to change AnswerOcclusionQuery's offsets (its docs/gears-notes.md).
REXCVAR_DEFINE_BOOL(renut_occlusion_real, false, "Banjo/Renut",
                    "deko3d, with blur_renut_occlusion_queries and a port's D3DQuery_Issue and GetData hooks: occlusion "
                    "queries answered with the GPU's real count of samples passed when it is in by the time the game "
                    "asks (visible until then): primitives behind walls culled as on the 360 (Gears-NX: 23 -> 26-27 "
                    "fps). false: every query reads 1000 samples passed, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
constexpr u32 kOcclusionPairs = 4096;  // ~100 queries a frame: a pair is handed out again ~40 frames later
std::unique_ptr<plume::RenderQueryPool> g_occlusion_pool;           // render thread
std::atomic<const volatile uint64_t *> g_occlusion_words{nullptr};  // its memory (CPU uncached), 2 words a report
std::atomic<bool> g_occlusion_pool_asked{false};
std::mutex g_occlusion_mutex;
struct OcclusionPair {
  u32 pair = 0;
  bool ended = false;
};
std::unordered_map<u32, OcclusionPair> g_occlusion_queries;  // by query object; g_occlusion_mutex
u32 g_occlusion_next = 0;
std::atomic<uint64_t> g_occlusion_counts[4];  // answered with a count above 0, with 0, not in yet, without a pair
}  // namespace
bool g_occlusion_query_open = false;  // render thread: between a BEGIN and its END (draw.cpp keeps such draws)

bool RealOcclusionOn() {
#if defined(PLUME_DEKO3D)
  static const bool on = REXCVAR_GET(renut_occlusion_real) && IsDeko3D() && banjo::renut_gpu::OcclusionQueriesOn();
  return on;
#else
  return false;
#endif
}

namespace {
void OcclusionReportLocked(u32 index) {
#if defined(PLUME_DEKO3D)
  VideoState &s = State();
  // Through the record wrapper: with the deko3d command stage (port 251) the list is the stage's proxy (plume's own call
  // on it aborted deko3d at the first query in Gears-NX).
  if (s.command_list && g_occlusion_pool)
    banjo::renut_gpu::record::ReportCounter(s.command_list, g_occlusion_pool.get(), index, 2);  // DkCounter_SamplesPassed
#else
  (void)index;
#endif
}
}  // namespace

// D3DQuery_Issue(query, flags), on the game's thread, after the game's own: BEGIN (flags bit 2) hands the query a pair
// and queues its first report, END (bit 1) its second; the draws between went into the stream in between (the deferred
// Begin*Vertices ones are flushed first).
void NoteOcclusionIssue(u32 query, u32 flags) {
  if (!RealOcclusionOn())
    return;
  const u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(flags & 3))
    return;
  const u32 device_va = QueryBe(q);
  if (IsRecordingCommandBuffer(device_va))
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words) {
    if (!g_occlusion_pool_asked.exchange(true)) {
      render_thread::Queue([] {
        VideoState &s = State();
        g_occlusion_pool = s.device ? s.device->createQueryPool(kOcclusionPairs * 2) : nullptr;
#if defined(PLUME_DEKO3D)
        if (g_occlusion_pool)
          g_occlusion_words.store(plume::Deko3DQueryPoolWords(g_occlusion_pool.get()), std::memory_order_release);
#endif
        RGPU_INFO("[renut] occlusion queries: a ring of {} report pairs {} (renut_occlusion_real)", kOcclusionPairs,
                  g_occlusion_pool ? "made" : "NOT made");
      });
    }
    return;
  }
  FlushDeferredVertices(device_va);
  u32 index;
  {
    std::lock_guard lock(g_occlusion_mutex);
    if (flags & 2) {  // BEGIN
      const u32 pair = g_occlusion_next++ % kOcclusionPairs;
      auto *w = const_cast<uint64_t *>(words) + size_t(pair) * 4;  // both reports' value and timestamp words
      w[0] = w[1] = w[2] = w[3] = 0;
      g_occlusion_queries[query] = OcclusionPair{pair, false};
      index = pair * 2;
    } else {  // END
      const auto it = g_occlusion_queries.find(query);
      if (it == g_occlusion_queries.end() || it->second.ended)
        return;
      it->second.ended = true;
      index = it->second.pair * 2 + 1;
    }
  }
  const bool begin = (flags & 2) != 0;
  render_thread::Queue([index, begin] {
    OcclusionReportLocked(index);
    g_occlusion_query_open = begin;
  });
}

// The samples GetData reads for an issued query: the GPU's count once both reports are in, else the fallback.
u32 OcclusionSamples(u32 query, u32 fallback) {
  if (!RealOcclusionOn())
    return fallback;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  u32 pair = 0;
  bool have = false;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end() && it->second.ended) {
      pair = it->second.pair;
      have = true;
    }
  }
  u32 samples = fallback;
  if (!have || !words) {
    g_occlusion_counts[3].fetch_add(1, std::memory_order_relaxed);
  } else {
    const volatile uint64_t *w = words + size_t(pair) * 4;
    if (w[1] && w[3]) {
      const uint64_t a = w[0], b = w[2];
      samples = b >= a ? u32(std::min<uint64_t>(b - a, 0xFFFFFFFFull)) : fallback;
      g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    } else {
      g_occlusion_counts[2].fetch_add(1, std::memory_order_relaxed);
    }
  }
  static std::atomic<uint32_t> calls{0};
  if ((calls.fetch_add(1, std::memory_order_relaxed) + 1) % 5000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real), so far: {} answered with the GPU's count ({} of them 0 "
              "samples: culled), {} not in yet (visible), {} without a pair (visible)",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load());
  return samples;
}

bool AnswerOcclusionQuery(u32 query) {
  if (!banjo::renut_gpu::OcclusionQueriesOn())
    return false;
  u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(q[20] & 0x40))
    return false;
  const u32 blocks = std::min<u32>(QueryBe(q + 148), 30);
  // Port 395 (Gears-NX): the GPU's count in the first block and 0 in the rest with renut_occlusion_real; off, 1000 in
  // every block, as before.
  const bool real = RealOcclusionOn();
  u32 samples = real ? OcclusionSamples(query, kQueryFakeSamples) : kQueryFakeSamples;
  bool answered = false;
  for (u32 i = 0; i < blocks; ++i) {
    const u32 pointer = QueryBe(q + 28 + 4 * i);
    if (!pointer)
      continue;
    // Every issued query, not only blocks holding the sentinel (under Renut they hold zeros or leftover memory): the
    // reference's answer for every query is 1000 passed.
    u8 *block = GuestPhysicalPtr<u8>(QueryBlockPhysical(pointer));
    std::memset(block, 0, 64);
    QueryLe(block + 0, samples);   // Total_A
    QueryLe(block + 16, samples);  // ZPass_A
    if (real)
      samples = 0;  // port 395: the later blocks add nothing (the count is the first block's)
    answered = true;
  }
  if (answered) {
    std::memset(q + 24, 0, 4);
    static uint32_t logged = 0;
    if (logged++ < 4)
      RGPU_INFO("[renut] occlusion query {:08X}: {} block(s) answered with {} samples passed, as the reference's GPU "
                "does (blur_renut_occlusion_queries)", query, blocks, kQueryFakeSamples);
  }
  return answered;
}
}  // namespace renut::gpu::native

// blur-nx (2026-11-10/11, port 76; its key 213): D3DQuery_GetData(query, data, size, flags) at the game's own address:
// the answer above, then the game's GetData (its __imp__), whose result the game gets. Under the emulated renderer the
// game's GetData alone (BANJO_RENUT_HOOK). One line in the hook list: RENUT_D3DQUERY_GETDATA_HOOK(sub_8224CD70);
// (blur-nx's address; the base registers none, see AnswerOcclusionQuery).
#define RENUT_D3DQUERY_GETDATA_HOOK(subroutine)                                                                   \
  REX_IMPORT(__imp__##subroutine, renut_query_get_data_original_##subroutine, u32(u32, u32, u32, u32));          \
  static u32 renut_query_get_data_##subroutine(u32 query, u32 data, u32 size, u32 flags) {                        \
    ::renut::gpu::native::AnswerOcclusionQuery(query);                                                            \
    return renut_query_get_data_original_##subroutine(query, data, size, flags);                                  \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_get_data_##subroutine)

// Port 395 (Gears-NX; renut_occlusion_real): a port's D3DQuery_Issue (the device at query +0, flags bit 2 BEGIN, bit 1
// END), the game's own first, then the query's report into the render thread's stream. One line in the hook list:
// RENUT_D3DQUERY_ISSUE_HOOK(sub_82242AC0); (Gears' address; the base registers none).
#define RENUT_D3DQUERY_ISSUE_HOOK(subroutine)                                                                     \
  REX_IMPORT(__imp__##subroutine, renut_query_issue_original_##subroutine, void(u32, u32));                       \
  static void renut_query_issue_##subroutine(u32 query, u32 flags) {                                              \
    renut_query_issue_original_##subroutine(query, flags);                                                        \
    ::renut::gpu::native::NoteOcclusionIssue(query, flags);                                                       \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_issue_##subroutine)

// Render states, by their index in N&B's table (off_82E506F0).
BANJO_RENUT_HOOK(sub_82469F90, SetRenderStateHook<10>);  // D3DDevice_SetRenderState_ZEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A000, SetRenderStateHook<11>);  // D3DDevice_SetRenderState_ZFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_82469FD0, SetRenderStateHook<12>);  // D3DDevice_SetRenderState_ZWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469898, SetRenderStateHook<13>);  // D3DDevice_SetRenderState_FillMode  // majistic-nx
BANJO_RENUT_HOOK(sub_82469868, SetRenderStateHook<14>);  // D3DDevice_SetRenderState_CullMode  // majistic-nx
BANJO_RENUT_HOOK(sub_82469900, SetRenderStateHook<15>);  // D3DDevice_SetRenderState_AlphaBlendEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469C90, SetRenderStateHook<16>);  // D3DDevice_SetRenderState_SeparateAlphaBlendEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469DB8, SetRenderStateHook<17>);  // D3DDevice_SetRenderState_BlendFactor  // majistic-nx
BANJO_RENUT_HOOK(sub_82469A20, SetRenderStateHook<18>);  // D3DDevice_SetRenderState_SrcBlend  // majistic-nx
BANJO_RENUT_HOOK(sub_82469AB0, SetRenderStateHook<19>);  // D3DDevice_SetRenderState_DestBlend  // majistic-nx
BANJO_RENUT_HOOK(sub_82469990, SetRenderStateHook<20>);  // D3DDevice_SetRenderState_BlendOp  // majistic-nx
BANJO_RENUT_HOOK(sub_82469BB0, SetRenderStateHook<21>);  // D3DDevice_SetRenderState_SrcBlendAlpha  // majistic-nx
BANJO_RENUT_HOOK(sub_82469C20, SetRenderStateHook<22>);  // D3DDevice_SetRenderState_DestBlendAlpha  // majistic-nx
BANJO_RENUT_HOOK(sub_82469B40, SetRenderStateHook<23>);  // D3DDevice_SetRenderState_BlendOpAlpha  // majistic-nx
BANJO_RENUT_HOOK(sub_824698C8, SetRenderStateHook<24>);  // D3DDevice_SetRenderState_AlphaTestEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469D28, SetRenderStateHook<25>);  // D3DDevice_SetRenderState_AlphaRef  // majistic-nx
BANJO_RENUT_HOOK(sub_82469D88, SetRenderStateHook<26>);  // D3DDevice_SetRenderState_AlphaFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A038, SetRenderStateHook<27>);  // D3DDevice_SetRenderState_StencilEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A078, SetRenderStateHook<28>);  // D3DDevice_SetRenderState_TwoSidedStencilMode  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A0E0, SetRenderStateHook<29>);  // D3DDevice_SetRenderState_StencilFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A118, SetRenderStateHook<30>);  // D3DDevice_SetRenderState_StencilZFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A150, SetRenderStateHook<31>);  // D3DDevice_SetRenderState_StencilPass  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A0B0, SetRenderStateHook<32>);  // D3DDevice_SetRenderState_StencilFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A250, SetRenderStateHook<33>);  // D3DDevice_SetRenderState_StencilRef  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A270, SetRenderStateHook<34>);  // D3DDevice_SetRenderState_StencilMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A290, SetRenderStateHook<35>);  // D3DDevice_SetRenderState_StencilWriteMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A1B0, SetRenderStateHook<36>);  // D3DDevice_SetRenderState_CCWStencilFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A1E8, SetRenderStateHook<37>);  // D3DDevice_SetRenderState_CCWStencilZFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A220, SetRenderStateHook<38>);  // D3DDevice_SetRenderState_CCWStencilPass  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A180, SetRenderStateHook<39>);  // D3DDevice_SetRenderState_CCWStencilFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A2B0, SetRenderStateHook<40>);  // D3DDevice_SetRenderState_CCWStencilRef  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A2D0, SetRenderStateHook<41>);  // D3DDevice_SetRenderState_CCWStencilMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A2F0, SetRenderStateHook<42>);  // D3DDevice_SetRenderState_CCWStencilWriteMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A310, SetRenderStateHook<43>);  // D3DDevice_SetRenderState_ClipPlaneEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A640, SetRenderStateHook<44>);  // D3DDevice_SetRenderState_PointSize  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A698, SetRenderStateHook<45>);  // D3DDevice_SetRenderState_PointSizeMin  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A630, SetRenderStateHook<46>);  // D3DDevice_SetRenderState_PointSpriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A6E8, SetRenderStateHook<47>);  // D3DDevice_SetRenderState_PointSizeMax  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A4E0, SetRenderStateHook<48>);  // D3DDevice_SetRenderState_MultiSampleAntiAlias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A510, SetRenderStateHook<49>);  // D3DDevice_SetRenderState_MultiSampleMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246C4D0, SetRenderStateHook<50>);  // D3DDevice_SetRenderState_ScissorTestEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A370, SetRenderStateHook<51>);  // D3DDevice_SetRenderState_SlopeScaleDepthBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A438, SetRenderStateHook<52>);  // D3DDevice_SetRenderState_DepthBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A530, SetRenderStateHook<53>);  // D3DDevice_SetRenderState_ColorWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A570, SetRenderStateHook<54>);  // D3DDevice_SetRenderState_ColorWriteEnable1  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A5B0, SetRenderStateHook<55>);  // D3DDevice_SetRenderState_ColorWriteEnable2  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A5F0, SetRenderStateHook<56>);  // D3DDevice_SetRenderState_ColorWriteEnable3  // majistic-nx
BANJO_RENUT_HOOK(sub_8246ADB8, SetRenderStateHook<57>);  // D3DDevice_SetRenderState_TessellationMode  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AD48, SetRenderStateHook<58>);  // D3DDevice_SetRenderState_MinTessellationLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AD80, SetRenderStateHook<59>);  // D3DDevice_SetRenderState_MaxTessellationLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A738, SetRenderStateHook<60>);  // D3DDevice_SetRenderState_Wrap0  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A758, SetRenderStateHook<61>);  // D3DDevice_SetRenderState_Wrap1  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A780, SetRenderStateHook<62>);  // D3DDevice_SetRenderState_Wrap2  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A7A8, SetRenderStateHook<63>);  // D3DDevice_SetRenderState_Wrap3  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A7D0, SetRenderStateHook<64>);  // D3DDevice_SetRenderState_Wrap4  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A7F8, SetRenderStateHook<65>);  // D3DDevice_SetRenderState_Wrap5  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A820, SetRenderStateHook<66>);  // D3DDevice_SetRenderState_Wrap6  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A848, SetRenderStateHook<67>);  // D3DDevice_SetRenderState_Wrap7  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A868, SetRenderStateHook<68>);  // D3DDevice_SetRenderState_Wrap8  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A888, SetRenderStateHook<69>);  // D3DDevice_SetRenderState_Wrap9  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A8B0, SetRenderStateHook<70>);  // D3DDevice_SetRenderState_Wrap10  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A8D8, SetRenderStateHook<71>);  // D3DDevice_SetRenderState_Wrap11  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A900, SetRenderStateHook<72>);  // D3DDevice_SetRenderState_Wrap12  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A928, SetRenderStateHook<73>);  // D3DDevice_SetRenderState_Wrap13  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A950, SetRenderStateHook<74>);  // D3DDevice_SetRenderState_Wrap14  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A978, SetRenderStateHook<75>);  // D3DDevice_SetRenderState_Wrap15  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA98, SetRenderStateHook<76>);  // D3DDevice_SetRenderState_ViewportEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AAE8, SetRenderStateHook<77>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AB80, SetRenderStateHook<78>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable1  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AC18, SetRenderStateHook<79>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable2  // majistic-nx
BANJO_RENUT_HOOK(sub_8246ACB0, SetRenderStateHook<80>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable3  // majistic-nx
BANJO_RENUT_HOOK(sub_8246ADF0, SetRenderStateHook<81>);  // D3DDevice_SetRenderState_HalfPixelOffset  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AE28, SetRenderStateHook<82>);  // D3DDevice_SetRenderState_PrimitiveResetEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AE58, SetRenderStateHook<83>);  // D3DDevice_SetRenderState_PrimitiveResetIndex  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AE80, SetRenderStateHook<84>);  // D3DDevice_SetRenderState_AlphaToMaskEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AEB0, SetRenderStateHook<85>);  // D3DDevice_SetRenderState_AlphaToMaskOffsets  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AED8, SetRenderStateHook<86>);  // D3DDevice_SetRenderState_GuardBand_X  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF08, SetRenderStateHook<87>);  // D3DDevice_SetRenderState_GuardBand_Y  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF38, SetRenderStateHook<88>);  // D3DDevice_SetRenderState_DiscardBand_X  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF60, SetRenderStateHook<89>);  // D3DDevice_SetRenderState_DiscardBand_Y  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B028, SetRenderStateHook<90>);  // D3DDevice_SetRenderState_HiStencilEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B058, SetRenderStateHook<91>);  // D3DDevice_SetRenderState_HiStencilWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B088, SetRenderStateHook<92>);  // D3DDevice_SetRenderState_HiStencilFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0B8, SetRenderStateHook<93>);  // D3DDevice_SetRenderState_HiStencilRef  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0D8, SetRenderStateHook<94>);  // D3DDevice_SetRenderState_PresentInterval  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0E8, SetRenderStateHook<95>);  // D3DDevice_SetRenderState_PresentImmediateThreshold  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF90, SetRenderStateHook<96>);  // D3DDevice_SetRenderState_HiZEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AFC0, SetRenderStateHook<97>);  // D3DDevice_SetRenderState_HiZWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469EB8, SetRenderStateHook<98>);  // D3DDevice_SetRenderState_LastPixel  // majistic-nx
BANJO_RENUT_HOOK(sub_82469EF0, SetRenderStateHook<99>);  // D3DDevice_SetRenderState_LineWidth  // majistic-nx
BANJO_RENUT_HOOK(sub_82469F60, SetRenderStateHook<100>);  // D3DDevice_SetRenderState_Buffer2Frames  // majistic-nx

// Sampler states, by their index in N&B's table (off_82E50BD0).
BANJO_RENUT_HOOK(sub_8246B880, SetSamplerStateHook<0>);  // D3DDevice_SetSamplerState_AddressU  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B8D0, SetSamplerStateHook<1>);  // D3DDevice_SetSamplerState_AddressV  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B920, SetSamplerStateHook<2>);  // D3DDevice_SetSamplerState_AddressW  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B810, SetSamplerStateHook<3>);  // D3DDevice_SetSamplerState_BorderColor  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B2B0, SetSamplerStateHook<4>);  // D3DDevice_SetSamplerState_MagFilter  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B108, SetSamplerStateHook<5>);  // D3DDevice_SetSamplerState_MinFilter  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B450, SetSamplerStateHook<6>);  // D3DDevice_SetSamplerState_MipFilter  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B670, SetSamplerStateHook<7>);  // D3DDevice_SetSamplerState_MipMapLodBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B710, SetSamplerStateHook<8>);  // D3DDevice_SetSamplerState_MaxMipLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B550, SetSamplerStateHook<9>);  // D3DDevice_SetSamplerState_MaxAnisotropy  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B3B0, SetSamplerStateHook<10>);  // D3DDevice_SetSamplerState_MagFilterZ  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B208, SetSamplerStateHook<11>);  // D3DDevice_SetSamplerState_MinFilterZ  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B4A8, SetSamplerStateHook<12>);  // D3DDevice_SetSamplerState_SeparateZFilterEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B790, SetSamplerStateHook<13>);  // D3DDevice_SetSamplerState_MinMipLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B970, SetSamplerStateHook<14>);  // D3DDevice_SetSamplerState_TrilinearThreshold  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B5C8, SetSamplerStateHook<15>);  // D3DDevice_SetSamplerState_AnisotropyBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B9C8, SetSamplerStateHook<16>);  // D3DDevice_SetSamplerState_HGradientExpBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BA20, SetSamplerStateHook<17>);  // D3DDevice_SetSamplerState_VGradientExpBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BA78, SetSamplerStateHook<18>);  // D3DDevice_SetSamplerState_WhiteBorderColorW  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BAD0, SetSamplerStateHook<19>);  // D3DDevice_SetSamplerState_PointBorderEnable  // majistic-nx

BANJO_RENUT_HOOK(sub_8246EE58, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture  // majistic-nx (XDK 2.0.11164)
BANJO_RENUT_UNHOOKED_HOOK(sub_82BF2578, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture_Inline (not present in Majin)
BANJO_RENUT_HOOK(sub_8246BC78, D3DDevice_SetStreamSource_hook);  // D3DDevice_SetStreamSource
BANJO_RENUT_HOOK(sub_8246BE20, D3DDevice_SetIndices_hook);  // D3DDevice_SetIndices
BANJO_RENUT_HOOK(sub_824618D0, D3DDevice_SetVertexDeclaration_hook);  // D3DDevice_SetVertexDeclaration
BANJO_RENUT_HOOK(sub_8246C4E0, D3DDevice_SetViewport_hook);  // D3DDevice_SetViewport
BANJO_RENUT_HOOK(sub_8246C278, D3D_SetViewport_hook);  // D3D_SetViewport
BANJO_RENUT_HOOK(sub_8246BB30, D3DDevice_SetScissorRect_hook);  // D3DDevice_SetScissorRect
BANJO_RENUT_HOOK(sub_82469578, D3D_SetSurfaceClip_hook);  // D3D_SetSurfaceClip
BANJO_RENUT_HOOK(sub_8246C610, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget
BANJO_RENUT_HOOK(sub_8246C960, D3DDevice_SetDepthStencilSurface_hook);  // D3DDevice_SetDepthStencilSurface
BANJO_RENUT_HOOK(sub_8246C580, D3D_SetSurfaceInfo_hook);  // D3D_SetSurfaceInfo
BANJO_RENUT_HOOK(sub_82466DD8, D3DDevice_SetPredication_hook);  // D3DDevice_SetPredication
BANJO_RENUT_UNHOOKED_HOOK_SHARED(sub_826411C0, D3DDevice_SetCommandBufferPredication_hook);  // D3DDevice_SetCommandBufferPredication (not linked)
BANJO_RENUT_HOOK(sub_82461A58, D3DDevice_SetShaderGPRAllocation_hook);  // D3DDevice_SetShaderGPRAllocation
BANJO_RENUT_HOOK(sub_82461010, D3D_CleanupGprAllocationSetup_hook);  // D3D_CleanupGprAllocationSetup
BANJO_RENUT_HOOK(sub_8247E9A0, D3DDevice_SetScreenExtentQueryMode_hook);  // D3DDevice_SetScreenExtentQueryMode
BANJO_RENUT_HOOK(sub_82466850, D3DDevice_UnsetAll_hook);  // D3DDevice_UnsetAll
BANJO_RENUT_HOOK(sub_8246C180, D3D_ResetAllState_hook);  // D3D_ResetAllState
BANJO_RENUT_UNHOOKED_HOOK_SHARED(sub_82634B90, D3D_InvalidateConstants_hook);  // D3D_InvalidateConstants (not linked)
BANJO_RENUT_HOOK(sub_824730D8, D3DDevice_BlockUntilIdle_hook);  // D3DDevice_BlockUntilIdle
BANJO_RENUT_HOOK(sub_8246CC38, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget_Thunk
BANJO_RENUT_HOOK(sub_8246BEB0, D3DDevice_GetRenderTarget_hook);  // D3DDevice_GetRenderTarget
BANJO_RENUT_HOOK(sub_8246BEF8, D3DDevice_GetDepthStencilSurface_hook);  // D3DDevice_GetDepthStencilSurface
BANJO_RENUT_HOOK(sub_8246BD98, D3DDevice_GetStreamSource_hook);  // D3DDevice_GetStreamSource
BANJO_RENUT_HOOK(sub_8246BC28, D3DDevice_GetViewport_hook);  // D3DDevice_GetViewport
BANJO_RENUT_HOOK(sub_8246C0D8, D3DDevice_SetClipPlane_hook);  // D3DDevice_SetClipPlane
BANJO_RENUT_UNHOOKED_HOOK(sub_82637138, D3DDevice_SetVertexFetchConstant_hook);  // D3DDevice_SetVertexFetchConstant (not linked; 0x8246C128 is SetBlendState)
BANJO_RENUT_HOOK(sub_82461348, D3DDevice_SetVertexShaderConstantB_hook);  // D3DDevice_SetVertexShaderConstantB
BANJO_RENUT_HOOK(sub_824613A8, D3DDevice_SetPixelShaderConstantB_hook);  // D3DDevice_SetPixelShaderConstantB
BANJO_RENUT_HOOK(sub_82461408, D3DDevice_SetVertexShaderConstantI_hook);  // D3DDevice_SetVertexShaderConstantI
BANJO_RENUT_HOOK(sub_82461460, D3DDevice_SetPixelShaderConstantI_hook);  // D3DDevice_SetPixelShaderConstantI
BANJO_RENUT_HOOK(sub_82470510, D3DDevice_GpuLoadShaderConstantF_hook);  // D3DDevice_GpuLoadShaderConstantF  // majistic-nx
BANJO_RENUT_UNHOOKED_HOOK(sub_8263ED90, D3DDevice_EndIndexedVertices_hook);  // D3DDevice_EndIndexedVertices (not linked)

// Render state getters, by their index in N&B's table (off_82E506F0, field 0).
BANJO_RENUT_HOOK(sub_82469FC8, GetRenderStateHook<10>);  // D3DDevice_GetRenderState_ZEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A028, GetRenderStateHook<11>);  // D3DDevice_GetRenderState_ZFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_82469FF0, GetRenderStateHook<12>);  // D3DDevice_GetRenderState_ZWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_824698B8, GetRenderStateHook<13>);  // D3DDevice_GetRenderState_FillMode  // majistic-nx
BANJO_RENUT_HOOK(sub_82469888, GetRenderStateHook<14>);  // D3DDevice_GetRenderState_CullMode  // majistic-nx
BANJO_RENUT_HOOK(sub_82469980, GetRenderStateHook<15>);  // D3DDevice_GetRenderState_AlphaBlendEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469D18, GetRenderStateHook<16>);  // D3DDevice_GetRenderState_SeparateAlphaBlendEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469E48, GetRenderStateHook<17>);  // D3DDevice_GetRenderState_BlendFactor  // majistic-nx
BANJO_RENUT_HOOK(sub_82469AA0, GetRenderStateHook<18>);  // D3DDevice_GetRenderState_SrcBlend  // majistic-nx
BANJO_RENUT_HOOK(sub_82469B30, GetRenderStateHook<19>);  // D3DDevice_GetRenderState_DestBlend  // majistic-nx
BANJO_RENUT_HOOK(sub_82469A10, GetRenderStateHook<20>);  // D3DDevice_GetRenderState_BlendOp  // majistic-nx
BANJO_RENUT_HOOK(sub_82469C10, GetRenderStateHook<21>);  // D3DDevice_GetRenderState_SrcBlendAlpha  // majistic-nx
BANJO_RENUT_HOOK(sub_82469C80, GetRenderStateHook<22>);  // D3DDevice_GetRenderState_DestBlendAlpha  // majistic-nx
BANJO_RENUT_HOOK(sub_82469BA0, GetRenderStateHook<23>);  // D3DDevice_GetRenderState_BlendOpAlpha  // majistic-nx
BANJO_RENUT_HOOK(sub_824698F0, GetRenderStateHook<24>);  // D3DDevice_GetRenderState_AlphaTestEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469D60, GetRenderStateHook<25>);  // D3DDevice_GetRenderState_AlphaRef  // majistic-nx
BANJO_RENUT_HOOK(sub_82469DA8, GetRenderStateHook<26>);  // D3DDevice_GetRenderState_AlphaFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A070, GetRenderStateHook<27>);  // D3DDevice_GetRenderState_StencilEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A0A0, GetRenderStateHook<28>);  // D3DDevice_GetRenderState_TwoSidedStencilMode  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A108, GetRenderStateHook<29>);  // D3DDevice_GetRenderState_StencilFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A140, GetRenderStateHook<30>);  // D3DDevice_GetRenderState_StencilZFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A170, GetRenderStateHook<31>);  // D3DDevice_GetRenderState_StencilPass  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A0D0, GetRenderStateHook<32>);  // D3DDevice_GetRenderState_StencilFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A268, GetRenderStateHook<33>);  // D3DDevice_GetRenderState_StencilRef  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A288, GetRenderStateHook<34>);  // D3DDevice_GetRenderState_StencilMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A2A8, GetRenderStateHook<35>);  // D3DDevice_GetRenderState_StencilWriteMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A1D8, GetRenderStateHook<36>);  // D3DDevice_GetRenderState_CCWStencilFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A210, GetRenderStateHook<37>);  // D3DDevice_GetRenderState_CCWStencilZFail  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A240, GetRenderStateHook<38>);  // D3DDevice_GetRenderState_CCWStencilPass  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A1A0, GetRenderStateHook<39>);  // D3DDevice_GetRenderState_CCWStencilFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A2C8, GetRenderStateHook<40>);  // D3DDevice_GetRenderState_CCWStencilRef  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A2E8, GetRenderStateHook<41>);  // D3DDevice_GetRenderState_CCWStencilMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A308, GetRenderStateHook<42>);  // D3DDevice_GetRenderState_CCWStencilWriteMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A358, GetRenderStateHook<43>);  // D3DDevice_GetRenderState_ClipPlaneEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A688, GetRenderStateHook<44>);  // D3DDevice_GetRenderState_PointSize  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A6D8, GetRenderStateHook<45>);  // D3DDevice_GetRenderState_PointSizeMin  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A638, GetRenderStateHook<46>);  // D3DDevice_GetRenderState_PointSpriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A728, GetRenderStateHook<47>);  // D3DDevice_GetRenderState_PointSizeMax  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A500, GetRenderStateHook<48>);  // D3DDevice_GetRenderState_MultiSampleAntiAlias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A528, GetRenderStateHook<49>);  // D3DDevice_GetRenderState_MultiSampleMask  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A368, GetRenderStateHook<50>);  // D3DDevice_GetRenderState_ScissorTestEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A418, GetRenderStateHook<51>);  // D3DDevice_GetRenderState_SlopeScaleDepthBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A4D0, GetRenderStateHook<52>);  // D3DDevice_GetRenderState_DepthBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A568, GetRenderStateHook<53>);  // D3DDevice_GetRenderState_ColorWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A5A8, GetRenderStateHook<54>);  // D3DDevice_GetRenderState_ColorWriteEnable1  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A5E8, GetRenderStateHook<55>);  // D3DDevice_GetRenderState_ColorWriteEnable2  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A628, GetRenderStateHook<56>);  // D3DDevice_GetRenderState_ColorWriteEnable3  // majistic-nx
BANJO_RENUT_HOOK(sub_8246ADE0, GetRenderStateHook<57>);  // D3DDevice_GetRenderState_TessellationMode  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AD70, GetRenderStateHook<58>);  // D3DDevice_GetRenderState_MinTessellationLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246ADA8, GetRenderStateHook<59>);  // D3DDevice_GetRenderState_MaxTessellationLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A998, GetRenderStateHook<60>);  // D3DDevice_GetRenderState_Wrap0  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A9A8, GetRenderStateHook<61>);  // D3DDevice_GetRenderState_Wrap1  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A9B8, GetRenderStateHook<62>);  // D3DDevice_GetRenderState_Wrap2  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A9C8, GetRenderStateHook<63>);  // D3DDevice_GetRenderState_Wrap3  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A9D8, GetRenderStateHook<64>);  // D3DDevice_GetRenderState_Wrap4  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A9E8, GetRenderStateHook<65>);  // D3DDevice_GetRenderState_Wrap5  // majistic-nx
BANJO_RENUT_HOOK(sub_8246A9F8, GetRenderStateHook<66>);  // D3DDevice_GetRenderState_Wrap6  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA08, GetRenderStateHook<67>);  // D3DDevice_GetRenderState_Wrap7  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA18, GetRenderStateHook<68>);  // D3DDevice_GetRenderState_Wrap8  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA28, GetRenderStateHook<69>);  // D3DDevice_GetRenderState_Wrap9  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA38, GetRenderStateHook<70>);  // D3DDevice_GetRenderState_Wrap10  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA48, GetRenderStateHook<71>);  // D3DDevice_GetRenderState_Wrap11  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA58, GetRenderStateHook<72>);  // D3DDevice_GetRenderState_Wrap12  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA68, GetRenderStateHook<73>);  // D3DDevice_GetRenderState_Wrap13  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA78, GetRenderStateHook<74>);  // D3DDevice_GetRenderState_Wrap14  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AA88, GetRenderStateHook<75>);  // D3DDevice_GetRenderState_Wrap15  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AAD8, GetRenderStateHook<76>);  // D3DDevice_GetRenderState_ViewportEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AB78, GetRenderStateHook<77>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AC10, GetRenderStateHook<78>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable1  // majistic-nx
BANJO_RENUT_HOOK(sub_8246ACA8, GetRenderStateHook<79>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable2  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AD40, GetRenderStateHook<80>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable3  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AE18, GetRenderStateHook<81>);  // D3DDevice_GetRenderState_HalfPixelOffset  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AE48, GetRenderStateHook<82>);  // D3DDevice_GetRenderState_PrimitiveResetEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AE78, GetRenderStateHook<83>);  // D3DDevice_GetRenderState_PrimitiveResetIndex  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AEA0, GetRenderStateHook<84>);  // D3DDevice_GetRenderState_AlphaToMaskEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AED0, GetRenderStateHook<85>);  // D3DDevice_GetRenderState_AlphaToMaskOffsets  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF00, GetRenderStateHook<86>);  // D3DDevice_GetRenderState_GuardBand_X  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF30, GetRenderStateHook<87>);  // D3DDevice_GetRenderState_GuardBand_Y  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF58, GetRenderStateHook<88>);  // D3DDevice_GetRenderState_DiscardBand_X  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AF88, GetRenderStateHook<89>);  // D3DDevice_GetRenderState_DiscardBand_Y  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B048, GetRenderStateHook<90>);  // D3DDevice_GetRenderState_HiStencilEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B078, GetRenderStateHook<91>);  // D3DDevice_GetRenderState_HiStencilWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0A8, GetRenderStateHook<92>);  // D3DDevice_GetRenderState_HiStencilFunc  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0D0, GetRenderStateHook<93>);  // D3DDevice_GetRenderState_HiStencilRef  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0E0, GetRenderStateHook<94>);  // D3DDevice_GetRenderState_PresentInterval  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B0F8, GetRenderStateHook<95>);  // D3DDevice_GetRenderState_PresentImmediateThreshold  // majistic-nx
BANJO_RENUT_HOOK(sub_8246AFB0, GetRenderStateHook<96>);  // D3DDevice_GetRenderState_HiZEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B018, GetRenderStateHook<97>);  // D3DDevice_GetRenderState_HiZWriteEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_82469EE0, GetRenderStateHook<98>);  // D3DDevice_GetRenderState_LastPixel  // majistic-nx
BANJO_RENUT_HOOK(sub_82469F30, GetRenderStateHook<99>);  // D3DDevice_GetRenderState_LineWidth  // majistic-nx
BANJO_RENUT_HOOK(sub_82469F80, GetRenderStateHook<100>);  // D3DDevice_GetRenderState_Buffer2Frames  // majistic-nx

// Sampler state getters (off_82E50BD0, field 0).
BANJO_RENUT_HOOK(sub_8246B8B8, GetSamplerStateHook<0>);  // D3DDevice_GetSamplerState_AddressU  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B908, GetSamplerStateHook<1>);  // D3DDevice_GetSamplerState_AddressV  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B958, GetSamplerStateHook<2>);  // D3DDevice_GetSamplerState_AddressW  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B858, GetSamplerStateHook<3>);  // D3DDevice_GetSamplerState_BorderColor  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B378, GetSamplerStateHook<4>);  // D3DDevice_GetSamplerState_MagFilter  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B1D0, GetSamplerStateHook<5>);  // D3DDevice_GetSamplerState_MinFilter  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B490, GetSamplerStateHook<6>);  // D3DDevice_GetSamplerState_MipFilter  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B6D0, GetSamplerStateHook<7>);  // D3DDevice_GetSamplerState_MipMapLodBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B780, GetSamplerStateHook<8>);  // D3DDevice_GetSamplerState_MaxMipLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B5B8, GetSamplerStateHook<9>);  // D3DDevice_GetSamplerState_MaxAnisotropy  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B440, GetSamplerStateHook<10>);  // D3DDevice_GetSamplerState_MagFilterZ  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B2A0, GetSamplerStateHook<11>);  // D3DDevice_GetSamplerState_MinFilterZ  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B540, GetSamplerStateHook<12>);  // D3DDevice_GetSamplerState_SeparateZFilterEnable  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B800, GetSamplerStateHook<13>);  // D3DDevice_GetSamplerState_MinMipLevel  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B9B0, GetSamplerStateHook<14>);  // D3DDevice_GetSamplerState_TrilinearThreshold  // majistic-nx
BANJO_RENUT_HOOK(sub_8246B628, GetSamplerStateHook<15>);  // D3DDevice_GetSamplerState_AnisotropyBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BA08, GetSamplerStateHook<16>);  // D3DDevice_GetSamplerState_HGradientExpBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BA60, GetSamplerStateHook<17>);  // D3DDevice_GetSamplerState_VGradientExpBias  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BAB8, GetSamplerStateHook<18>);  // D3DDevice_GetSamplerState_WhiteBorderColorW  // majistic-nx
BANJO_RENUT_HOOK(sub_8246BB18, GetSamplerStateHook<19>);  // D3DDevice_GetSamplerState_PointBorderEnable  // majistic-nx
