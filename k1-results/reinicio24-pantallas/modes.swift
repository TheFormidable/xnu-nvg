import CoreGraphics
import Foundation
var n: UInt32 = 0; var ids = [CGDirectDisplayID](repeating: 0, count: 8)
CGGetOnlineDisplayList(8, &ids, &n)
func s(_ m: CGDisplayMode) -> String { String(format: "%dx%d px %dx%d %.3fHz id=0x%x flags=0x%x usable=%d", m.width, m.height, m.pixelWidth, m.pixelHeight, m.refreshRate, m.ioDisplayModeID, m.ioFlags, m.isUsableForDesktopGUI() ? 1:0) }
for d in ids.prefix(Int(n)) {
  let cur = CGDisplayCopyDisplayMode(d)
  print("display 0x\(String(d,radix:16)) current: \(cur.map(s) ?? "nil")")
  for dup in [false,true] {
    let o = dup ? [kCGDisplayShowDuplicateLowResolutionModes as String: true] as CFDictionary : nil
    let l = (CGDisplayCopyAllDisplayModes(d, o) as? [CGDisplayMode]) ?? []
    let def = l.filter { $0.ioFlags & 4 != 0 }
    print("== dup=\(dup) count=\(l.count) default=\(def.count) currentInList=\(l.contains { $0.ioDisplayModeID == cur?.ioDisplayModeID })")
    l.forEach { print("  " + s($0)) }
  }
  let h = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_NOW)
  typealias N = @convention(c) (UInt32, UnsafeMutablePointer<Int32>) -> Int32
  typealias G = @convention(c) (UInt32, Int32, UnsafeMutableRawPointer, Int32) -> Int32
  if let a = dlsym(h,"CGSGetNumberOfDisplayModes"), let b = dlsym(h,"CGSGetDisplayModeDescriptionOfLength"), let c = dlsym(h,"CGSGetCurrentDisplayMode") {
    var cnt: Int32 = 0; _ = unsafeBitCast(a,to:N.self)(d,&cnt)
    var cm: Int32 = -1; _ = unsafeBitCast(c,to:N.self)(d,&cm)
    print("== CGS count=\(cnt) currentIndex=\(cm)")
    for i in 0..<cnt {
      var buf = [UInt8](repeating: 0, count: 0xd4)
      let e = buf.withUnsafeMutableBytes { unsafeBitCast(b,to:G.self)(d,i,$0.baseAddress!,0xd4) }
      let w = buf.withUnsafeBytes { r in (0..<12).map { r.load(fromByteOffset: $0*4, as: UInt32.self) } }
      print("  cgs[\(i)] e=\(e) " + w.map{String(format:"%x",$0)}.joined(separator:" "))
    }
  }
}
