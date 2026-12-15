import Metal
import IOSurface
import Foundation
let a = CommandLine.arguments
let mode = a[1], ds = a[2], st = a[3], extra = a.count > 4 ? a[4] : "-"   // tex|surf  none|d32|d32s8  nostate|state|noattach
let dev = MTLCreateSystemDefaultDevice()!
let src = """
#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; float2 uv; };
vertex V vs(uint i [[vertex_id]]) { float2 c = float2(i & 1, i >> 1); return { float4(c * 2 - 1, 0, 1), c }; }
fragment float4 fs(V v [[stage_in]]) { return float4(v.uv, 0.5, 1); }
"""
let lib = try dev.makeLibrary(source: src, options: nil)
let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: 256, height: 256, mipmapped: false)
td.usage = [.shaderRead, .renderTarget]; td.storageMode = .managed
let tex: MTLTexture
if mode == "tex" { tex = dev.makeTexture(descriptor: td)! } else {
  let s = IOSurfaceCreate([kIOSurfaceWidth: 256, kIOSurfaceHeight: 256, kIOSurfaceBytesPerElement: 4, kIOSurfaceBytesPerRow: 1024, kIOSurfacePixelFormat: 0x42475241] as CFDictionary)!
  tex = dev.makeTexture(descriptor: td, iosurface: s, plane: 0)!
}
let pd = MTLRenderPipelineDescriptor()
pd.vertexFunction = lib.makeFunction(name: "vs"); pd.fragmentFunction = lib.makeFunction(name: "fs")
pd.colorAttachments[0].pixelFormat = .bgra8Unorm
let rp = MTLRenderPassDescriptor()
rp.colorAttachments[0].texture = tex; rp.colorAttachments[0].loadAction = .clear; rp.colorAttachments[0].storeAction = .store
func make(_ surf: Bool) -> MTLTexture { if !surf { return dev.makeTexture(descriptor: td)! }
  let s = IOSurfaceCreate([kIOSurfaceWidth: 256, kIOSurfaceHeight: 256, kIOSurfaceBytesPerElement: 4, kIOSurfaceBytesPerRow: 1024, kIOSurfacePixelFormat: 0x42475241] as CFDictionary)!
  return dev.makeTexture(descriptor: td, iosurface: s, plane: 0)! }
if extra == "tex2" || extra == "surf2" { pd.colorAttachments[1].pixelFormat = .bgra8Unorm; rp.colorAttachments[1].texture = make(extra == "surf2"); rp.colorAttachments[1].loadAction = .clear; rp.colorAttachments[1].storeAction = .store }
if extra == "resolve" { let m = MTLTextureDescriptor(); m.textureType = .type2DMultisample; m.pixelFormat = .bgra8Unorm; m.width = 256; m.height = 256; m.sampleCount = 4; m.storageMode = .private; m.usage = .renderTarget
  rp.colorAttachments[0].texture = dev.makeTexture(descriptor: m)!; rp.colorAttachments[0].resolveTexture = tex; rp.colorAttachments[0].storeAction = .multisampleResolve; pd.rasterSampleCount = 4 }
if ds != "none" {
  let f: MTLPixelFormat = ds == "d32" ? .depth32Float : .depth32Float_stencil8
  pd.depthAttachmentPixelFormat = f; if ds == "d32s8" { pd.stencilAttachmentPixelFormat = f }
  let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: f, width: 256, height: 256, mipmapped: false)
  d.usage = .renderTarget; d.storageMode = .private
  if extra == "resolve" { d.textureType = .type2DMultisample; d.sampleCount = 4 }
  let dt = dev.makeTexture(descriptor: d)!
  rp.depthAttachment.texture = dt; if ds == "d32s8" { rp.stencilAttachment.texture = dt }
}
let ps = try dev.makeRenderPipelineState(descriptor: pd)
let idx: [UInt16] = [0, 1, 2, 3]
let ib = dev.makeBuffer(bytes: idx, length: 8, options: [])!
let cb = dev.makeCommandQueue()!.makeCommandBuffer()!
let e = cb.makeRenderCommandEncoder(descriptor: rp)!
e.setRenderPipelineState(ps)
if st == "state" { let d = MTLDepthStencilDescriptor(); d.depthCompareFunction = .always; e.setDepthStencilState(dev.makeDepthStencilState(descriptor: d)!) }
e.drawIndexedPrimitives(type: .triangleStrip, indexCount: 4, indexType: .uint16, indexBuffer: ib, indexBufferOffset: 0, instanceCount: 1)
e.endEncoding(); let sem = DispatchSemaphore(value: 0); cb.addCompletedHandler { _ in sem.signal() }; cb.commit()
if sem.wait(timeout: .now() + 4) == .timedOut { print(mode, ds, st, extra, "HANG status", cb.status.rawValue); fflush(stdout); _exit(2) }
var px = [UInt8](repeating: 0, count: 4)
if mode == "tex" { let b = dev.makeBuffer(length: 1024, options: .storageModeShared)!; let c = dev.makeCommandQueue()!.makeCommandBuffer()!; let bl = c.makeBlitCommandEncoder()!
  bl.copy(from: tex, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 128, y: 128, z: 0), sourceSize: MTLSize(width: 1, height: 1, depth: 1), to: b, destinationOffset: 0, destinationBytesPerRow: 1024, destinationBytesPerImage: 1024); bl.endEncoding(); c.commit(); c.waitUntilCompleted()
  memcpy(&px, b.contents(), 4) } else { IOSurfaceLock(tex.iosurface!, .readOnly, nil); memcpy(&px, IOSurfaceGetBaseAddress(tex.iosurface!) + 128 * 1024 + 512, 4); IOSurfaceUnlock(tex.iosurface!, .readOnly, nil) }
print(mode, ds, st, extra, "status", cb.status.rawValue, "error", cb.error.map { "\($0.localizedDescription)" } ?? "-", "pixel", px)
