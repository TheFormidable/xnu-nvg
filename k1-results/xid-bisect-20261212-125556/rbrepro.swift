import SwiftUI
import AppKit
struct Content: View {
  var body: some View {
    TimelineView(.animation) { tl in
      let t = tl.date.timeIntervalSinceReferenceDate
      VStack(spacing: 12) {
        HStack { ForEach(["wifi","airplane","moon.fill","speaker.wave.3.fill","sun.max.fill"], id: \.self) { n in
          Image(systemName: n).font(.system(size: 28)).padding(10).background(Circle().fill(.blue.gradient)).shadow(radius: 4) } }
        Canvas { c, s in
          for i in 0..<12 { var p = Path(); p.move(to: CGPoint(x: 10+Double(i)*28, y: 10))
            p.addCurve(to: CGPoint(x: 40+Double(i)*25, y: s.height-10), control1: CGPoint(x: 120*abs(sin(t)), y: 40), control2: CGPoint(x: 300, y: 70))
            c.stroke(p, with: .color(.orange), lineWidth: 3); c.fill(p, with: .color(.green.opacity(0.2))) }
          c.draw(Image(systemName: "star.fill"), in: CGRect(x: 40, y: 20, width: 60, height: 60)) }.frame(width: 380, height: 140)
        RoundedRectangle(cornerRadius: 24).fill(LinearGradient(colors: [.red,.purple], startPoint: .leading, endPoint: .trailing))
          .frame(width: 300, height: 40).blur(radius: 1).overlay(Text("Centro de control \(Int(t)%100)").font(.title2))
      }.padding().drawingGroup()
    }
  }
}
let app = NSApplication.shared
app.setActivationPolicy(.accessory)
let w = NSWindow(contentRect: NSRect(x: 80, y: 80, width: 440, height: 340), styleMask: [.titled], backing: .buffered, defer: false)
w.title = "prueba RenderBox (se cierra sola)"
w.contentView = NSHostingView(rootView: Content())
w.orderFrontRegardless()
DispatchQueue.main.asyncAfter(deadline: .now() + 6) { exit(0) }
app.run()
