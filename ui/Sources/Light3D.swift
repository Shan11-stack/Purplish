import SceneKit
import ImageIO

/// Light quality on the 3D stage: the studio environment and the dither.
///
/// Banding: the dark glass and the steel carry wide, shallow gradients (the studio reflection,
/// the key light's falloff) that an 8-bit frame can only show as rings one level apart. Each phone material ends
/// with ±1 level of triangular noise, added in sRGB steps (so it is the same strength in the darks as in the lights)
/// before the frame quantizes it: the rings turn into grain far below what the eye picks up. Done per material, not
/// as a full-screen pass, so the view's multisampling keeps the edges smooth.
enum Light3D {
    static let fragment = """
    #pragma body
    {
        float2 dpx = in.fragmentPosition.xy;
        float3 dq = fract(float3(dpx.xyx) * 0.1031); dq += dot(dq, dq.yzx + 33.33);
        float3 dr = fract(float3(dpx.xyx + 17.17) * 0.1031); dr += dot(dr, dr.yzx + 33.33);
        float dn = fract((dq.x + dq.y) * dq.z) + fract((dr.x + dr.y) * dr.z) - 1.0;   // triangular, -1..1
        float3 dc = max(_output.color.rgb, float3(0.0));
        float3 ds = select(1.055 * pow(dc, float3(1.0 / 2.4)) - 0.055, dc * 12.92, dc <= 0.0031308) + dn / 255.0;
        ds = max(ds, float3(0.0));
        _output.color.rgb = select(pow((ds + 0.055) / 1.055, float3(2.4)), ds / 12.92, ds <= 0.04045);
    }
    """

    /// Adds the dither to every material under `root` but the live screen's (its pixels stay exact); materials that
    /// already have a fragment modifier keep theirs.
    static func dither(_ root: SCNNode) {
        root.enumerateHierarchy { n, _ in
            guard n.name != "display" else { return }
            for m in n.geometry?.materials ?? [] {
                var mods = m.shaderModifiers ?? [:]
                guard mods[.fragment] == nil else { continue }
                mods[.fragment] = fragment
                m.shaderModifiers = mods
            }
        }
    }

    /// A/B switch (purplish.env): PURPLISH_3D_HDR=1 renders in HDR with tone mapping and lights the stage with a
    /// real studio HDRI (3d/hdri/studio.exr, Poly Haven CC0) instead of the drawn `studio()` map.
    /// PURPLISH_3D_EXPOSURE (camera stops, default 0: it would scale the screen too), PURPLISH_3D_ENV (environment
    /// intensity, default 2.0) and PURPLISH_3D_KEY (key light factor, default 2.0; 2.8 clipped white fronts) tune it.
    static let hdr = ProcessInfo.processInfo.environment["PURPLISH_3D_HDR"] != "0"   // on unless =0
    static func envValue(_ key: String, _ def: CGFloat) -> CGFloat {
        ProcessInfo.processInfo.environment[key].flatMap { Double($0) }.map { CGFloat($0) } ?? def
    }
    static func hdri() -> URL? { Bundle.main.url(forResource: "studio", withExtension: "exr") }

    /// The HDRI resampled to `width` x width/2 (bilinear, PURPLISH_3D_HDRI_W, default 2048) with every channel clamped
    /// to `peak` (PURPLISH_3D_PEAK, default 4). Still equirectangular, so SceneKit maps it exactly as it maps the file.
    /// Why: the screen glass is a perfect mirror drawn additively over the screen. From the 1K file SceneKit's cube map
    /// was coarse (the softbox showed as blocky steps there, user report from the picker's tilt), and the softbox's
    /// raw HDR values (far above 1) added up to a flat white blob.
    static func hdriEquirect(width: Int = Int(envValue("PURPLISH_3D_HDRI_W", 2048)),
                             peak: Float = Float(envValue("PURPLISH_3D_PEAK", 4)), soft: Bool = false) -> CGImage? {
        guard let url = hdri(), let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let im = CGImageSourceCreateImageAtIndex(src, 0, nil),
              let lin = CGColorSpace(name: CGColorSpace.extendedLinearSRGB) else { return nil }
        let w = im.width, h = im.height, ow = max(width, 16), oh = ow / 2
        let info = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.floatComponents.rawValue | CGBitmapInfo.byteOrder32Little.rawValue
        var px = [Float](repeating: 0, count: w * h * 4)
        let ok = px.withUnsafeMutableBytes { buf -> Bool in
            guard let ctx = CGContext(data: buf.baseAddress, width: w, height: h, bitsPerComponent: 32, bytesPerRow: w * 16,
                                      space: lin, bitmapInfo: info) else { return false }
            ctx.draw(im, in: CGRect(x: 0, y: 0, width: w, height: h)); return true
        }
        guard ok else { return nil }
        var out = [Float](repeating: 1, count: ow * oh * 4)
        var best: Float = -1
        let gain = Float(envValue("PURPLISH_3D_SCREEN_GAIN", 2.8)), knee = Float(envValue("PURPLISH_3D_SCREEN_KNEE", 0.25))
        for j in 0..<oh {
            let y = min(max((Float(j) + 0.5) * Float(h) / Float(oh) - 0.5, 0), Float(h - 1))
            let y0 = Int(y), y1 = min(y0 + 1, h - 1), fy = y - Float(y0)
            for i in 0..<ow {
                let x = (Float(i) + 0.5) * Float(w) / Float(ow) - 0.5
                let xf = floor(x), fx = x - xf
                let x0 = ((Int(xf) % w) + w) % w, x1 = (x0 + 1) % w      // wraps round the seam
                let o = (j * ow + i) * 4
                for c in 0..<3 {
                    let a = px[(y0 * w + x0) * 4 + c] * (1 - fx) + px[(y0 * w + x1) * 4 + c] * fx
                    let b = px[(y1 * w + x0) * 4 + c] * (1 - fx) + px[(y1 * w + x1) * 4 + c] * fx
                    var v = max(a * (1 - fy) + b * fy, 0)
                    if soft {   // gain, then above the knee roll off towards knee + 1: no plateau edge, darks kept
                        v *= gain
                        if v > knee { let e = v - knee; v = knee + e / (1 + e) }
                        out[o + c] = v
                    } else { out[o + c] = min(v, peak) }
                }
                let l = (a0(px, y0, x0, w) )   // unclamped brightness at the source texel
                if l > best { best = l; peakUV = CGPoint(x: (CGFloat(i) + 0.5) / CGFloat(ow), y: (CGFloat(j) + 0.5) / CGFloat(oh)) }
            }
        }
        let data = out.withUnsafeBytes { Data($0) } as CFData
        guard let prov = CGDataProvider(data: data) else { return nil }
        return CGImage(width: ow, height: oh, bitsPerComponent: 32, bitsPerPixel: 128, bytesPerRow: ow * 16, space: lin,
                       bitmapInfo: CGBitmapInfo(rawValue: info), provider: prov, decode: nil, shouldInterpolate: true,
                       intent: .defaultIntent)
    }

    private static func a0(_ px: [Float], _ y: Int, _ x: Int, _ w: Int) -> Float {
        let o = (y * w + x) * 4; return px[o] * 0.2126 + px[o + 1] * 0.7152 + px[o + 2] * 0.0722
    }
    /// Where the HDRI is brightest (u, v in 0...1, v from the top), found while resampling it.
    static var peakUV = CGPoint(x: 0.5, y: 0.35)

    /// The screen glass's reflection: one wide, soft glow where the HDRI's brightest light is, on near black. The
    /// HDRI itself showed in the mirror-smooth glass as a recognisable studio softbox with ragged edges (user: wanted
    /// a soft blob of light instead). PURPLISH_3D_BLOB_R (glow radius, fraction of the map width, default 0.14).
    static let blob: CGImage? = {
        _ = equirect   // sets peakUV
        let w = 1024, h = 512
        guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 16, bytesPerRow: 0,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                  bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue | CGBitmapInfo.byteOrder16Little.rawValue) else { return nil }
        ctx.setFillColor(CGColor(gray: 0.0, alpha: 1)); ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
        let r = CGFloat(w) * envValue("PURPLISH_3D_BLOB_R", 0.14)
        // Smooth falloff (approx. gaussian): many stops, no edge.
        var cols: [CGColor] = [], locs: [CGFloat] = []
        for k in 0...16 { let t = CGFloat(k) / 16; cols.append(CGColor(gray: exp(-4 * t * t), alpha: 1)); locs.append(t) }
        let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceGray(), colors: cols as CFArray, locations: locs)!
        let c = CGPoint(x: peakUV.x * CGFloat(w), y: (1 - peakUV.y) * CGFloat(h))   // CG y-up
        ctx.setBlendMode(.screen)
        for dx in [-CGFloat(w), 0, CGFloat(w)] {   // wrap round the seam
            ctx.drawRadialGradient(grad, startCenter: CGPoint(x: c.x + dx, y: c.y), startRadius: 0,
                                   endCenter: CGPoint(x: c.x + dx, y: c.y), endRadius: r, options: [])
        }
        return ctx.makeImage()
    }()

    /// The screen glass's reflection: the HDRI with its values rolled off (x / (1 + x)), so the studio still shows
    /// in the glass but its bright softbox tops out softly instead of washing the screen out (user: keep the
    /// reflections, not too washed out). PURPLISH_3D_SCREEN=blob uses the soft glow `blob` instead.
    static let screenReflection: CGImage? = hdr
        ? (ProcessInfo.processInfo.environment["PURPLISH_3D_SCREEN"] == "blob" ? blob : hdriEquirect(soft: true)) : nil

    /// The upsampled HDRI, made once (the stage lighting and the screen glass's reflection share it).
    static let equirect: CGImage? = hdr ? hdriEquirect() : nil

    /// The HDRI as six cube faces (+X, -X, +Y, -Y, +Z, -Z), bilinearly resampled from the equirectangular file.
    /// Given the 1K equirect itself, SceneKit made a coarse cube map: in the near-mirror screen glass its bright window
    /// showed as blocky steps. `face` px per side (PURPLISH_3D_CUBE, default 512) is finer than the source, so the
    /// reflection stays smooth. Float linear sRGB, so the HDR values survive.
    static func hdriCube(face n: Int = Int(envValue("PURPLISH_3D_CUBE", 512))) -> [CGImage]? {
        guard let url = hdri(), let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let im = CGImageSourceCreateImageAtIndex(src, 0, nil),
              let lin = CGColorSpace(name: CGColorSpace.extendedLinearSRGB) else { return nil }
        let w = im.width, h = im.height
        let info = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.floatComponents.rawValue | CGBitmapInfo.byteOrder32Little.rawValue
        var px = [Float](repeating: 0, count: w * h * 4)
        let ok = px.withUnsafeMutableBytes { buf -> Bool in
            guard let ctx = CGContext(data: buf.baseAddress, width: w, height: h, bitsPerComponent: 32, bytesPerRow: w * 16,
                                      space: lin, bitmapInfo: info) else { return false }
            ctx.draw(im, in: CGRect(x: 0, y: 0, width: w, height: h)); return true
        }
        guard ok else { return nil }
        func sample(_ u: Float, _ v: Float, _ out: inout [Float], _ o: Int) {   // u wraps, v clamps; row 0 = top
            let x = u * Float(w) - 0.5, y = min(max(v * Float(h) - 0.5, 0), Float(h - 1))
            let x0 = Int(floor(x)), y0 = Int(y), fx = x - floor(x), fy = y - Float(y0)
            let y1 = min(y0 + 1, h - 1)
            for c in 0..<3 {
                func p(_ xi: Int, _ yi: Int) -> Float { px[(yi * w + ((xi % w) + w) % w) * 4 + c] }
                let a = p(x0, y0) * (1 - fx) + p(x0 + 1, y0) * fx, b = p(x0, y1) * (1 - fx) + p(x0 + 1, y1) * fx
                out[o + c] = a * (1 - fy) + b * fy
            }
            out[o + 3] = 1
        }
        var faces: [CGImage] = []
        for f in 0..<6 {
            var out = [Float](repeating: 0, count: n * n * 4)
            for j in 0..<n {
                let t = 2 * (Float(j) + 0.5) / Float(n) - 1
                for i in 0..<n {
                    let s = 2 * (Float(i) + 0.5) / Float(n) - 1
                    let d: SIMD3<Float>
                    switch f {
                    case 0: d = SIMD3(1, -t, -s)
                    case 1: d = SIMD3(-1, -t, s)
                    case 2: d = SIMD3(s, 1, t)
                    case 3: d = SIMD3(s, -1, -t)
                    case 4: d = SIMD3(s, -t, 1)
                    default: d = SIMD3(-s, -t, -1)
                    }
                    let l = (d.x * d.x + d.y * d.y + d.z * d.z).squareRoot()
                    let u = 0.5 + atan2(d.x, -d.z) / (2 * .pi), v = acos(max(-1, min(1, d.y / l))) / .pi
                    sample(u, v, &out, (j * n + i) * 4)
                }
            }
            let data = out.withUnsafeBytes { Data($0) } as CFData
            guard let prov = CGDataProvider(data: data),
                  let img = CGImage(width: n, height: n, bitsPerComponent: 32, bitsPerPixel: 128, bytesPerRow: n * 16, space: lin,
                                    bitmapInfo: CGBitmapInfo(rawValue: info), provider: prov, decode: nil, shouldInterpolate: true,
                                    intent: .defaultIntent) else { return nil }
            faces.append(img)
        }
        return faces
    }

    /// Studio environment for the steel and glass reflections: dark floor, bright band above the horizon, two window
    /// lights. 16 bits a channel at 512x256 (it was 8-bit 256x128, whose steps showed in the glass), and the windows
    /// have soft edges, as a real softbox does, so their reflections fall off instead of cutting out.
    static func studio() -> CGImage? {
        let w = 512, h = 256
        guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 16, bytesPerRow: 0,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                  bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue | CGBitmapInfo.byteOrder16Little.rawValue) else { return nil }
        let colors = [CGColor(gray: 0.04, alpha: 1), CGColor(gray: 0.12, alpha: 1), CGColor(gray: 0.9, alpha: 1), CGColor(gray: 0.35, alpha: 1)]
        let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceGray(), colors: colors as CFArray, locations: [0, 0.45, 0.62, 1])!
        ctx.drawLinearGradient(grad, start: .zero, end: CGPoint(x: 0, y: h), options: [])   // CG y-up: row h = top of sky
        let s = CGFloat(w) / 256   // the old layout, scaled
        ctx.setShadow(offset: .zero, blur: 10 * s, color: CGColor(gray: 1, alpha: 0.9))
        ctx.setFillColor(CGColor(gray: 1, alpha: 0.9))
        ctx.fill(CGRect(x: 42 * s, y: 82 * s, width: 36 * s, height: 22 * s))
        ctx.fill(CGRect(x: 172 * s, y: 78 * s, width: 22 * s, height: 30 * s))
        return ctx.makeImage()
    }
}
