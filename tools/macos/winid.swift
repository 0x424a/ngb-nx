// winid <pid>: prints the CGWindowID of the largest on-screen window owned by pid (for screencapture -l).
import CoreGraphics
import Foundation
let pid = Int32(CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "0") ?? 0
let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] ?? []
var best: (Int, Double) = (0, 0)
for w in list {
  guard let p = w[kCGWindowOwnerPID as String] as? Int32, p == pid,
        let n = w[kCGWindowNumber as String] as? Int,
        let b = w[kCGWindowBounds as String] as? [String: Double] else { continue }
  let area = (b["Width"] ?? 0) * (b["Height"] ?? 0)
  if area > best.1 { best = (n, area) }
}
if best.0 != 0 { print(best.0) } else { exit(1) }
