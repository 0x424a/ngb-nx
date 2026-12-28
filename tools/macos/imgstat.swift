// imgstat <png> [top-crop-px]: prints "mean=<0-255> std=<..> nonblack=<fraction> colors=<distinct coarse colours>"
// over the image minus the top crop (the emulator window's title/menu bar). Used to tell "visible output" from black.
import CoreGraphics
import Foundation
import ImageIO
let a = CommandLine.arguments
guard a.count > 1, let src = CGImageSourceCreateWithURL(URL(fileURLWithPath: a[1]) as CFURL, nil),
      let img = CGImageSourceCreateImageAtIndex(src, 0, nil) else { print("error"); exit(1) }
let crop = a.count > 2 ? Int(a[2]) ?? 0 : 0
let w = img.width, h = img.height
var px = [UInt8](repeating: 0, count: w * h * 4)
let ctx = CGContext(data: &px, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                    space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
ctx.draw(img, in: CGRect(x: 0, y: 0, width: w, height: h))
var sum = 0.0, sq = 0.0, n = 0.0, nb = 0.0
var cols = Set<Int>()
for y in stride(from: crop, to: h - 60, by: 2) { for x in stride(from: 0, to: w, by: 2) {
  let i = (y * w + x) * 4
  let r = Double(px[i]), g = Double(px[i+1]), b = Double(px[i+2])
  let l = 0.299*r + 0.587*g + 0.114*b
  sum += l; sq += l*l; n += 1; if l > 16 { nb += 1 }
  cols.insert((Int(px[i]) >> 5) << 6 | (Int(px[i+1]) >> 5) << 3 | (Int(px[i+2]) >> 5))
}}
let m = sum / max(n, 1)
print(String(format: "mean=%.1f std=%.1f nonblack=%.3f colors=%d", m, (sq / max(n, 1) - m*m).squareRoot(), nb / max(n, 1), cols.count))
