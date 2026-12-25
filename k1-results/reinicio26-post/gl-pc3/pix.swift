import CoreGraphics; import ImageIO; import Foundation
let u = URL(fileURLWithPath: CommandLine.arguments[1])
guard let src = CGImageSourceCreateWithURL(u as CFURL, nil), let img = CGImageSourceCreateImageAtIndex(src, 0, nil) else { print("PIX none"); exit(1) }
let W = img.width, H = img.height; var px = [UInt8](repeating: 0, count: 4)
let ctx = CGContext(data: &px, width: 1, height: 1, bitsPerComponent: 8, bytesPerRow: 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
ctx.draw(img, in: CGRect(x: -W/2, y: -H/2, width: W, height: H))
print("PIX \(W)x\(H) centre rgba \(px[0]) \(px[1]) \(px[2]) \(px[3]) \(px[1] > 200 && px[0] < 60 && px[2] < 60 ? "VERDE" : "NO-VERDE")")
