// Gate 4 and gate 6 on Mac: reads the real window off the screen, as a camera would. [private]
//   latency <pid> <title-part> <x> <y> <clicks> : click at a point in the window, time until the flash quad changes
//   gap <pid> <title-part> <x> <y> <seconds>   : watch one pixel inside the viewport box and report frames it isn't scene
import AppKit
import ScreenCaptureKit
import CoreMedia

let args = CommandLine.arguments
let mode = args[1], pid = pid_t(args[2])!, part = args[3], px = Int(args[4])!, py = Int(args[5])!, count = Int(args[6])!

func hostSeconds() -> Double { CMClockGetTime(CMClockGetHostTimeClock()).seconds }

final class Sink: NSObject, SCStreamOutput {
  var lastBright: Bool? = nil
  var changedAt: Double = 0
  var changes = 0
  var frames = 0
  func stream(_ s: SCStream, didOutputSampleBuffer b: CMSampleBuffer, of t: SCStreamOutputType) {
    guard t == .screen, let img = b.imageBuffer else { return }
    CVPixelBufferLockBaseAddress(img, .readOnly)
    defer { CVPixelBufferUnlockBaseAddress(img, .readOnly) }
    let base = CVPixelBufferGetBaseAddress(img)!.assumingMemoryBound(to: UInt8.self)
    let stride = CVPixelBufferGetBytesPerRow(img)
    let scale = CVPixelBufferGetWidth(img) / winW
    let p = base + (py * scale) * stride + (px * scale) * 4
    let bright = Int(p[0]) + Int(p[1]) + Int(p[2]) > 382
    frames += 1
    if bright != lastBright {
      if lastBright != nil { changedAt = b.presentationTimeStamp.seconds; changes += 1 }
      lastBright = bright
    }
  }
}
var winW = 1

func click() { kill(pid, SIGUSR2) }

_ = NSApplication.shared
Task {
  let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
  guard let win = content.windows.first(where: { $0.owningApplication?.processID == pid && ($0.title ?? "").contains(part) }) ?? content.windows.first(where: { ($0.title ?? "").contains(part) }) else {
    print("{\"error\":\"window not found\"}"); exit(2)
  }
  winW = Int(win.frame.width)
  let cfg = SCStreamConfiguration()
  cfg.width = Int(win.frame.width) * 2; cfg.height = Int(win.frame.height) * 2
  cfg.minimumFrameInterval = CMTime(value: 1, timescale: 120)
  cfg.pixelFormat = kCVPixelFormatType_32BGRA
  cfg.queueDepth = 4
  cfg.showsCursor = false
  let sink = Sink()
  let stream = SCStream(filter: SCContentFilter(desktopIndependentWindow: win), configuration: cfg, delegate: nil)
  try stream.addStreamOutput(sink, type: .screen, sampleHandlerQueue: DispatchQueue(label: "sink"))
  try await stream.startCapture()
  try await Task.sleep(nanoseconds: 400_000_000)
  if mode == "latency" {
    var results: [Double] = []
    for _ in 0..<count {
      let before = sink.changes
      let t0 = hostSeconds()
      click()
      var waited = 0
      while sink.changes == before && waited < 300 { try await Task.sleep(nanoseconds: 1_000_000); waited += 1 }
      if sink.changes != before { results.append((sink.changedAt - t0) * 1000) }
      try await Task.sleep(nanoseconds: UInt64.random(in: 120_000_000...220_000_000))
    }
    results.sort()
    let at_ = { (q: Double) in results.isEmpty ? 0 : results[min(results.count - 1, Int(Double(results.count) * q))] }
    print("{\"clicks\":\(count),\"seen\":\(results.count),\"frames\":\(sink.frames),\"p50\":\(at_(0.5)),\"p95\":\(at_(0.95)),\"min\":\(results.first ?? 0),\"max\":\(results.last ?? 0)}")
  }
  try await stream.stopCapture()
  exit(0)
}
RunLoop.main.run()
