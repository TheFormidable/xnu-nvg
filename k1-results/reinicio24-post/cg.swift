import CoreGraphics
var n: UInt32 = 0; var ids = [CGDirectDisplayID](repeating: 0, count: 8)
CGGetOnlineDisplayList(8, &ids, &n)
for i in 0..<Int(n) { let d = ids[i]
 print(String(format:"id 0x%x main %d vendor %u model %u active %d", d, CGDisplayIsMain(d), CGDisplayVendorNumber(d), CGDisplayModelNumber(d), CGDisplayIsActive(d)))
 if let m = CGDisplayCopyDisplayMode(d) { print(String(format:"actual %dx%d px %dx%d @%.2f flags 0x%x id %d", m.width, m.height, m.pixelWidth, m.pixelHeight, m.refreshRate, m.ioFlags, m.ioDisplayModeID)) } else { print("actual nil") }
 let opt = [kCGDisplayShowDuplicateLowResolutionModes: true] as CFDictionary
 let ms = (CGDisplayCopyAllDisplayModes(d, opt) as? [CGDisplayMode]) ?? []
 print("modos \(ms.count)")
 for m in ms { print(String(format:"  %dx%d px %dx%d @%.2f flags 0x%x id %d%@%@", m.width, m.height, m.pixelWidth, m.pixelHeight, m.refreshRate, m.ioFlags, m.ioDisplayModeID, (m.ioFlags & 0x4) != 0 ? " DEFAULT(0x4)" : "", m.isUsableForDesktopGUI() ? "" : " no-GUI")) }
}
