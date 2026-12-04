// Lists the main display's modes as CoreGraphics sees them (IOKit mode ID, size, refresh, IOKit flags), or switches
// to one for this login session only. No root needed.  usage: swift modes.swift [ioDisplayModeID]
import CoreGraphics
let d = CGMainDisplayID()
let o = [kCGDisplayShowDuplicateLowResolutionModes: kCFBooleanTrue] as CFDictionary
let ms = (CGDisplayCopyAllDisplayModes(d, o) as? [CGDisplayMode]) ?? []
let cur = CGDisplayCopyDisplayMode(d)?.ioDisplayModeID
let a = CommandLine.arguments
if a.count == 1 {
    for m in ms {
        print("id \(m.ioDisplayModeID) \(m.width)x\(m.height) px \(m.pixelWidth)x\(m.pixelHeight) @ \(m.refreshRate) Hz"
              + " flags 0x\(String(m.ioFlags, radix: 16))\(m.ioDisplayModeID == cur ? " CURRENT" : "")")
    }
} else if let id = Int32(a[1]), let m = ms.first(where: { $0.ioDisplayModeID == id }) {
    var c: CGDisplayConfigRef?
    CGBeginDisplayConfiguration(&c)
    CGConfigureDisplayWithDisplayMode(c, d, m, nil)
    print("set \(id): \(CGCompleteDisplayConfiguration(c, .forSession).rawValue)")
} else {
    print("no mode with id \(a[1])")
}
