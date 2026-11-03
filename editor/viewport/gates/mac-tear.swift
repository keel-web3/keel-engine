// The E3 tear gate on Mac: records a window and reads each frame for a torn picture or a hole beside it. [private]
//   mac-tear <pid> <title-part> <seconds> <movie.mp4>
// The viewport draws a green edge in probe mode. In one frame that edge must sit at one x on every row.
import AppKit
import AVFoundation
import ScreenCaptureKit

let args = CommandLine.arguments
let pid = pid_t(args[1])!, part = args[2], seconds = Double(args[3])!, movie = URL(fileURLWithPath: args[4])

final class Sink: NSObject, SCStreamOutput {
  var frames = 0, read = 0, torn = 0, holes = 0, worst = 0
  var edges = Set<Int>()
  var writer: AVAssetWriter?, input: AVAssetWriterInput?
  func stream(_ s: SCStream, didOutputSampleBuffer b: CMSampleBuffer, of t: SCStreamOutputType) {
    guard t == .screen, let img = b.imageBuffer else { return }
    frames += 1
    if let w = writer, let i = input {
      if w.status == .unknown { w.startWriting(); w.startSession(atSourceTime: b.presentationTimeStamp) }
      if i.isReadyForMoreMediaData { i.append(b) }
    }
    CVPixelBufferLockBaseAddress(img, .readOnly)
    defer { CVPixelBufferUnlockBaseAddress(img, .readOnly) }
    let base = CVPixelBufferGetBaseAddress(img)!.assumingMemoryBound(to: UInt8.self)
    let stride = CVPixelBufferGetBytesPerRow(img), w = CVPixelBufferGetWidth(img), h = CVPixelBufferGetHeight(img)
    var rights: [Int] = []
    var hole = false
    for y in Swift.stride(from: 0, to: h, by: 12) {
      let row = base + y * stride
      var left = -1, right = -1
      for x in 0..<w where row[x * 4] < 70 && row[x * 4 + 1] > 190 && row[x * 4 + 2] < 70 {
        if left < 0 { left = x }
        right = x
      }
      if left < 0 || right - left < 40 { continue }
      rights.append(right)
      if right + 3 < w {
        let c = row + (right + 3) * 4
        if (c[0] == 16 && c[1] == 13 && c[2] == 12) || (c[0] == 10 && c[1] == 8 && c[2] == 5) { hole = true }
      }
    }
    if rights.count < 4 { return }
    read += 1
    let spread = rights.max()! - rights.min()!
    worst = max(worst, spread)
    if spread > 2 { torn += 1 }
    if hole { holes += 1 }
    edges.insert(rights.max()!)
  }
}

_ = NSApplication.shared
Task {
  let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
  guard let win = content.windows.first(where: { $0.owningApplication?.processID == pid && ($0.title ?? "").contains(part) }) ?? content.windows.first(where: { ($0.title ?? "").contains(part) }) else {
    print("{\"error\":\"window not found\"}"); exit(2)
  }
  let size = NSScreen.main!.frame.size
  let cfg = SCStreamConfiguration()
  cfg.width = Int(size.width) * 2; cfg.height = Int(size.height) * 2
  cfg.minimumFrameInterval = CMTime(value: 1, timescale: 120)
  cfg.pixelFormat = kCVPixelFormatType_32BGRA
  cfg.queueDepth = 6
  cfg.showsCursor = false
  let sink = Sink()
  try? FileManager.default.removeItem(at: movie)
  let writer = try AVAssetWriter(outputURL: movie, fileType: .mp4)
  let input = AVAssetWriterInput(mediaType: .video, outputSettings: [AVVideoCodecKey: AVVideoCodecType.h264, AVVideoWidthKey: cfg.width, AVVideoHeightKey: cfg.height])
  input.expectsMediaDataInRealTime = true
  writer.add(input)
  sink.writer = writer; sink.input = input
  let stream = SCStream(filter: SCContentFilter(desktopIndependentWindow: win), configuration: cfg, delegate: nil)
  try stream.addStreamOutput(sink, type: .screen, sampleHandlerQueue: DispatchQueue(label: "sink"))
  try await stream.startCapture()
  print("recording"); fflush(stdout)
  try await Task.sleep(nanoseconds: UInt64(seconds * 1e9))
  try await stream.stopCapture()
  input.markAsFinished()
  await writer.finishWriting()
  print("{\"frames\":\(sink.frames),\"read\":\(sink.read),\"torn\":\(sink.torn),\"holes\":\(sink.holes),\"worstSpread\":\(sink.worst),\"widths\":\(sink.edges.count)}")
  exit(0)
}
RunLoop.main.run()
