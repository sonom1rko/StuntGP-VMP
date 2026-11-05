// Draws the app's icon, 1024 x 1024: a checkered flag band under a loop of track, on the macOS icon shape.
// Usage: swift tools/porting/macos_icon.swift <output.png>
import AppKit

let size = 1024.0
let image = NSImage(size: NSSize(width: size, height: size))
image.lockFocus()
let context = NSGraphicsContext.current!.cgContext

// The margin and corner radius of a macOS icon.
let plate = CGRect(x: 100, y: 100, width: 824, height: 824)
let shape = CGPath(roundedRect: plate, cornerWidth: 186, cornerHeight: 186, transform: nil)
context.addPath(shape)
context.clip()
let sky = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(),
                     colors: [CGColor(red: 0.98, green: 0.36, blue: 0.10, alpha: 1),
                              CGColor(red: 0.10, green: 0.08, blue: 0.30, alpha: 1)] as CFArray,
                     locations: [0, 1])!
context.drawLinearGradient(sky, start: CGPoint(x: 512, y: 100), end: CGPoint(x: 512, y: 924), options: [])

// Checkered band along the bottom.
let square = 69.0
for row in 0..<3 {
    for column in 0..<14 {
        let dark = (row + column) % 2 == 0
        context.setFillColor(dark ? CGColor(gray: 0.06, alpha: 1) : CGColor(gray: 0.97, alpha: 1))
        context.fill(CGRect(x: 40 + Double(column) * square, y: 100 + Double(row) * square, width: square, height: square))
    }
}

// The loop: a road that climbs, turns over and runs on.
let road = CGMutablePath()
road.move(to: CGPoint(x: 60, y: 345))
road.addLine(to: CGPoint(x: 480, y: 345))
road.addCurve(to: CGPoint(x: 720, y: 560), control1: CGPoint(x: 640, y: 345), control2: CGPoint(x: 720, y: 430))
road.addCurve(to: CGPoint(x: 512, y: 770), control1: CGPoint(x: 720, y: 690), control2: CGPoint(x: 630, y: 770))
road.addCurve(to: CGPoint(x: 305, y: 560), control1: CGPoint(x: 395, y: 770), control2: CGPoint(x: 305, y: 690))
road.addCurve(to: CGPoint(x: 545, y: 345), control1: CGPoint(x: 305, y: 430), control2: CGPoint(x: 385, y: 345))
road.addLine(to: CGPoint(x: 964, y: 345))
context.setLineCap(.butt)
context.setLineJoin(.round)
context.addPath(road)
context.setStrokeColor(CGColor(gray: 0.97, alpha: 1))
context.setLineWidth(82)
context.strokePath()
context.addPath(road)
context.setStrokeColor(CGColor(gray: 0.13, alpha: 1))
context.setLineWidth(62)
context.strokePath()
context.addPath(road)
context.setStrokeColor(CGColor(red: 1, green: 0.82, blue: 0.20, alpha: 1))
context.setLineWidth(7)
context.setLineDash(phase: 0, lengths: [34, 28])
context.strokePath()
image.unlockFocus()

let bitmap = NSBitmapImageRep(data: image.tiffRepresentation!)!
try! bitmap.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
