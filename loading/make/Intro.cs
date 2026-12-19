using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

// The logo's intro, frame by frame: the snake fades in as a 6 (a neon glow round it), spins and
// coils into the ouroboros; a striped sunset sun sinks and shrinks into the boulder; Sisyphus fades
// in; the last frames blend into the logo itself (ViceRecolor.Make), so the end is exactly it.
// The snake's body is unrolled into a strip (polar band round the ring) and laid along a curve whose
// turning is blended from the 6's to the ring's; its head is carried rigidly at the body's end.
public static class ViceIntro {
    const int S = 2;                                       // the logo's working scale (as Make(source, 2))
    static float Clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
    static float Smooth(float a, float b, float x) { float t = Clamp((x - a) / (b - a)); return t * t * (3 - 2 * t); }
    static float Smoother(float t) { t = Clamp(t); return t * t * t * (t * (t * 6 - 15) + 10); }
    static float Lerp(float a, float b, float t) { return a + (b - a) * t; }

    static float Sample(float[] p, int w, int h, double x, double y) {
        if (x < 0 || y < 0 || x >= w - 1 || y >= h - 1) return 0;
        int ix = (int)x, iy = (int)y; float fx = (float)(x - ix), fy = (float)(y - iy);
        int i = iy * w + ix;
        return (p[i] * (1 - fx) + p[i + 1] * fx) * (1 - fy) + (p[i + w] * (1 - fx) + p[i + w + 1] * fx) * fy;
    }

    // Renders `frames` frames at `fps` into outDir (000.jpg ...), each frameSide square.
    public static string Render(string source, string outDir, int frameSide, int frames, float fps, long quality) {
        Bitmap src0 = new Bitmap(source);
        int w = src0.Width * S, h = src0.Height * S;
        Bitmap src = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        using (Graphics g = Graphics.FromImage(src)) {
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.DrawImage(src0, 0, 0, w, h);
        }
        int[] raw = new int[w * h];
        BitmapData d = src.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(d.Scan0, raw, 0, raw.Length);
        src.UnlockBits(d);
        float[] ink = new float[w * h];
        for (int i = 0; i < raw.Length; i++) ink[i] = Clamp((215f - ViceRecolor.Lum(Color.FromArgb(raw[i]))) / 150f);

        // The drawing's measures (as Make).
        int cx = 310 * S, cy = 324 * S, bx = 406 * S, by = 403 * S, br = 53 * S;
        int disc = (212 + 14) * S;
        int side = 2 * disc + 2 * S, ox = cx - side / 2, oy = cy - side / 2;
        float rm = 190 * S;                                  // the ring's middle
        bool[] fig = new bool[w * h];
        float[] rockA = new float[w * h];
        float[] snakeSrc = new float[w * h], headSrc = new float[w * h];
        double th0 = -66 * Math.PI / 180, span = 306 * Math.PI / 180;   // the body: from the tail at -66 deg clockwise
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int i = y * w + x;
                double dx = x - cx, dy = y - cy, rr = Math.Sqrt(dx * dx + dy * dy);
                fig[i] = y > 335 * S && x > 275 * S && x < 466 * S && rr < 161 * S;
                double rdx = x - bx, rdy = y - by;
                rockA[i] = Clamp((float)((br - Math.Sqrt(rdx * rdx + rdy * rdy)) / (1.5 * S)));
                if (fig[i] || (rockA[i] > 0 && rr < 168 * S)) continue;
                double deg = Math.Atan2(dy, dx) * 180 / Math.PI;
                bool headSector = deg >= -120 && deg <= -66 && rr <= 236 * S;
                bool headInside = rr < 150 * S && y < 300 * S;
                if (headSector || headInside) headSrc[i] = ink[i]; else snakeSrc[i] = ink[i];
            }

        // The strip: n_s along the body, n_v across (radii 150..236).
        int ns = 4800, nv = 380;
        float rho0 = 150 * S, rho1 = 236 * S;
        float[] strip = new float[ns * nv];
        for (int a = 0; a < ns; a++) {
            double th = th0 + span * a / (ns - 1);
            double c = Math.Cos(th), sn = Math.Sin(th);
            for (int b = 0; b < nv; b++) {
                double rho = rho0 + (rho1 - rho0) * b / (nv - 1);
                strip[a * nv + b] = Sample(snakeSrc, w, h, cx + rho * c, cy + rho * sn);
            }
        }
        float L = (float)(rm * span);                         // the body's length
        // How far the body's ink reaches across the strip, and the head's inked points (from the neck),
        // for keeping the coiling snake inside the disc.
        float vReach = 0;
        for (int a = 0; a < ns; a += 8)
            for (int b = 0; b < nv; b++)
                if (strip[a * nv + b] > 0.08f) vReach = Math.Max(vReach, Math.Abs(rho0 + (rho1 - rho0) * b / (nv - 1) - rm));
        System.Collections.Generic.List<double[]> headPts = new System.Collections.Generic.List<double[]>();

        // The 6's turning (radians per unit length of s): a loop of 345 deg over s 0..0.70, then the
        // stem rising and curling right (55 deg, most near its top); smoothed at the join.
        double[] k6 = new double[ns];
        double aLoop = 0.70, loopTurn = 345 * Math.PI / 180, stemTurn = 55 * Math.PI / 180;
        double stemW = 0;
        for (int a = 0; a < ns; a++) { double s = (double)a / (ns - 1); if (s >= aLoop) stemW += Math.Pow((s - aLoop) / (1 - aLoop), 1.5); }
        for (int a = 0; a < ns; a++) {
            double s = (double)a / (ns - 1);
            k6[a] = s < aLoop ? loopTurn / aLoop : stemTurn * Math.Pow((s - aLoop) / (1 - aLoop), 1.5) / (stemW / (ns - 1));
        }
        int win = (int)(0.05 * ns);
        double[] k6s = new double[ns];
        for (int a = 0; a < ns; a++) {
            double sum = 0; int n = 0;
            for (int b = Math.Max(0, a - win); b <= Math.Min(ns - 1, a + win); b++) { sum += k6[b]; n++; }
            k6s[a] = sum / n;
        }
        double kRing = span;

        // The ring's own points, for its centroid (the curve at the end sits exactly on it).
        double gRx = 0, gRy = 0;
        for (int a = 0; a < ns; a++) { double th = th0 + span * a / (ns - 1); gRx += cx + rm * Math.Cos(th); gRy += cy + rm * Math.Sin(th); }
        gRx /= ns; gRy /= ns;
        double endHeadingRing = (240 + 90) * Math.PI / 180;     // the heading at the body's end (the neck)
        double pEndX = cx + rm * Math.Cos(240 * Math.PI / 180), pEndY = cy + rm * Math.Sin(240 * Math.PI / 180);
        for (int y = 0; y < h; y += 3 * S)
            for (int x = 0; x < w; x += 3 * S)
                if (headSrc[y * w + x] > 0.12f) headPts.Add(new double[] { x - pEndX, y - pEndY });
        // The finished ring and head never shrink: the limit is at least their own reach.
        double ringFar = rm + vReach;
        foreach (double[] q in headPts) ringFar = Math.Max(ringFar, Math.Sqrt((pEndX + q[0] - cx) * (pEndX + q[0] - cx) + (pEndY + q[1] - cy) * (pEndY + q[1] - cy)));
        float limit = (float)Math.Max(disc - 5 * S, ringFar + 1);

        // The logo itself, for the last frames.
        Bitmap logo = ViceRecolor.Make(source, S);
        int[] logoPx = new int[side * side];
        BitmapData ld = logo.LockBits(new Rectangle(0, 0, side, side), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(ld.Scan0, logoPx, 0, logoPx.Length);
        logo.UnlockBits(ld);

        float[] ghost = ViceRecolor.Hex(0xE8F8FF), line = ViceRecolor.Hex(0x1FA9C2), edgeC = ViceRecolor.Hex(0x1A0833), mid = ViceRecolor.Hex(0x3A0F6E);
        float[] pink = ViceRecolor.Hex(0xFF2E97);
        int n2 = side * side;
        float[] bgR = new float[n2], bgG = new float[n2], bgB = new float[n2], discA = new float[n2];
        for (int y = 0; y < side; y++)
            for (int x = 0; x < side; x++) {
                double dx = x + ox - cx, dy = y + oy - cy; float rr = (float)Math.Sqrt(dx * dx + dy * dy);
                float[] c = ViceRecolor.Mix(mid, edgeC, (float)Math.Pow(Math.Min(1f, rr / disc), 1.6));
                int i = y * side + x;
                bgR[i] = c[0]; bgG[i] = c[1]; bgB[i] = c[2]; discA[i] = Clamp((disc - rr) / (2f * S));
            }

        Directory.CreateDirectory(outDir);
        foreach (string f in Directory.GetFiles(outDir, "*.jpg")) File.Delete(f);
        ImageCodecInfo jpg = null;
        foreach (ImageCodecInfo e in ImageCodecInfo.GetImageEncoders()) if (e.MimeType == "image/jpeg") jpg = e;
        EncoderParameters ep = new EncoderParameters(1);
        ep.Param[0] = new EncoderParameter(System.Drawing.Imaging.Encoder.Quality, quality);

        double[] px = new double[ns], py = new double[ns], ph = new double[ns];
        float[] accV = new float[n2], accW = new float[n2], tailV = new float[n2], tailW = new float[n2];
        float[] snake = new float[n2], lineA = new float[n2], sunA = new float[n2], figA = new float[n2];
        float[] oR = new float[n2], oG = new float[n2], oB = new float[n2];
        for (int f = 0; f < frames; f++) {
            float T = f / fps;
            float e = Smoother((T - 0.6f) / 2.2f);             // the morph, 0.6 s .. 2.8 s
            float snakeVis = Smooth(0f, 0.6f, T);
            float sunVis = Smooth(1.6f, 2.3f, T);
            float sunGo = Smoother((T - 2.3f) / 1.4f);           // the sun sets, 2.3 s .. 3.7 s
            float figVis = Smooth(3.1f, 3.8f, T);
            float toLogo = Smooth(3.8f, 4.1f, T);
            float sigma = Lerp(0.78f, 1f, e);

            // The curve: heading at the end, back along the turning; positions from the start.
            double spin = -2 * Math.PI * (1 - e);
            double endH = Lerp((float)(325 * Math.PI / 180), (float)endHeadingRing, e) + spin;
            double ds = 1.0 / (ns - 1);
            ph[ns - 1] = endH;
            for (int a = ns - 2; a >= 0; a--) {
                double ka = (1 - e) * k6s[a] + e * kRing, kb = (1 - e) * k6s[a + 1] + e * kRing;
                ph[a] = ph[a + 1] - ds * (ka + kb) / 2;
            }
            px[0] = 0; py[0] = 0;
            for (int a = 1; a < ns; a++) {
                double hm = (ph[a - 1] + ph[a]) / 2;
                px[a] = px[a - 1] + sigma * L * ds * Math.Cos(hm);
                py[a] = py[a - 1] + sigma * L * ds * Math.Sin(hm);
            }
            double gx = 0, gy = 0;
            for (int a = 0; a < ns; a++) { gx += px[a]; gy += py[a]; }
            gx /= ns; gy /= ns;
            double dX = Lerp((float)(cx - 6 * S), (float)gRx, e), dY = Lerp((float)(cy + 34 * S), (float)gRy, e);
            for (int a = 0; a < ns; a++) { px[a] += dX - gx; py[a] += dY - gy; }
            // Kept inside the disc: shrunk about its middle while any of it would reach past the edge.
            for (int pass = 0; pass < 3; pass++) {
                double far = 0;
                for (int a = 0; a < ns; a += 4) far = Math.Max(far, Math.Sqrt((px[a] - cx) * (px[a] - cx) + (py[a] - cy) * (py[a] - cy)) + sigma * vReach);
                double hd = (Lerp((float)(325 * Math.PI / 180), (float)endHeadingRing, e) + spin) - endHeadingRing;
                double hc = Math.Cos(hd), hs = Math.Sin(hd);
                foreach (double[] q in headPts) {
                    double X = px[ns - 1] + sigma * (hc * q[0] - hs * q[1]), Y = py[ns - 1] + sigma * (hs * q[0] + hc * q[1]);
                    far = Math.Max(far, Math.Sqrt((X - cx) * (X - cx) + (Y - cy) * (Y - cy)));
                }
                if (far <= limit) break;
                double k = limit / far;
                sigma *= (float)k;
                for (int a = 0; a < ns; a++) { px[a] = dX + (px[a] - dX) * k; py[a] = dY + (py[a] - dY) * k; }
            }

            // The body along the curve (splatted). As a 6 it is a plain stroke with round ends; it turns
            // into the snake (its scales, the tail tapered) while it coils.
            float snakeness = Smooth(0.15f, 0.85f, e);
            Array.Clear(accV, 0, n2); Array.Clear(accW, 0, n2); Array.Clear(tailV, 0, n2); Array.Clear(tailW, 0, n2);
            for (int a = 0; a < ns; a++) {
                float s = (float)a / (ns - 1);
                float taper = Lerp(Smooth(0f, 0.07f, s), 1f, e);
                float ends = Smooth(0f, 0.012f, s) * Smooth(0f, 0.012f, 1 - s);
                double nx = Math.Sin(ph[a]), ny = -Math.Cos(ph[a]);
                float[] V = s < 0.12f ? tailV : accV, W = s < 0.12f ? tailW : accW;
                for (int b = 0; b < nv; b++) {
                    double v = rho0 + (rho1 - rho0) * b / (nv - 1) - rm;
                    float plain = Clamp((float)((17 * S - Math.Abs(v)) / (1.5 * S))) * ends;
                    float g = Lerp(plain, strip[a * nv + b] * taper, snakeness);
                    double X = px[a] + sigma * v * nx - ox, Y = py[a] + sigma * v * ny - oy;
                    if (X < 0 || Y < 0 || X >= side - 1 || Y >= side - 1) continue;
                    int ix = (int)X, iy = (int)Y; float fx = (float)(X - ix), fy = (float)(Y - iy);
                    int i = iy * side + ix;
                    float w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
                    V[i] += g * w00; W[i] += w00; V[i + 1] += g * w10; W[i + 1] += w10;
                    V[i + side] += g * w01; W[i + side] += w01; V[i + side + 1] += g * w11; W[i + side + 1] += w11;
                }
            }
            for (int i = 0; i < n2; i++)
                snake[i] = Math.Max(accW[i] > 1e-4f ? accV[i] / accW[i] : 0, tailW[i] > 1e-4f ? tailV[i] / tailW[i] : 0);
            // The head, carried rigidly at the body's end, growing in as the 6 becomes the snake.
            float headVis = Smooth(0.35f, 0.85f, e);
            double dh = endH - endHeadingRing, cosd = Math.Cos(dh), sind = Math.Sin(dh);
            double hx = px[ns - 1], hy = py[ns - 1];
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++) {
                    double qx = x + ox - hx, qy = y + oy - hy;
                    double sx = pEndX + (cosd * qx + sind * qy) / sigma, sy = pEndY + (-sind * qx + cosd * qy) / sigma;
                    if (headVis <= 0 || sx < 200 * S || sx > 420 * S || sy < 90 * S || sy > 330 * S) continue;
                    float g = Sample(headSrc, w, h, sx, sy) * headVis;
                    int i = y * side + x;
                    if (g > snake[i]) snake[i] = g;
                }

            // The sun: from the ring's middle, large and striped, down to the boulder.
            float sX = Lerp(310 * S, bx, sunGo), sY = Lerp(292 * S, by, sunGo), sR = Lerp(92 * S, br, sunGo);
            float stripes = 1 - sunGo;
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++) {
                    int i = y * side + x;
                    float X = x + ox, Y = y + oy;
                    lineA[i] = (fig[(y + oy) * w + x + ox] || rockA[(y + oy) * w + x + ox] > 0) ? ink[(y + oy) * w + x + ox] * figVis : 0;
                    if (sunVis <= 0) { sunA[i] = 0; continue; }
                    float dd = (float)Math.Sqrt((X - sX) * (X - sX) + (Y - sY) * (Y - sY));
                    float a = Clamp((sR - dd) / (1.5f * S));
                    if (a > 0 && stripes > 0 && Y > sY) {
                        float yy = (Y - sY) / sR, period = 0.2f * sR, gap = period * (0.12f + 0.5f * yy) * stripes;
                        float m = (Y - sY) % period;
                        float cut = Clamp(Math.Min(m - 0f, gap - m) + 0.5f);
                        a *= 1 - cut * Clamp(gap);
                    }
                    sunA[i] = a * sunVis;
                }

            // Layers, as the logo has them: the disc, the sun, Sisyphus' lines, the 6's neon glow, the ghost, the pink halo.
            float kA = Lerp(0.50f, 0.20f, e), kM = Lerp(0.28f, 0.12f, e);
            float[] mist = ViceRecolor.Blur(snake, side, side, 3 * S);
            float glowK = 0.45f * (1 - e) * snakeVis;
            float[] glow = glowK > 0 ? ViceRecolor.Blur(snake, side, side, 7 * S) : null;
            for (int i = 0; i < n2; i++) figA[i] = Math.Max(sunA[i], lineA[i]);
            bool anyFig = sunVis > 0 || figVis > 0;
            float[] halo = anyFig ? ViceRecolor.Blur(figA, side, side, 4 * S) : null;
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++) {
                    int i = y * side + x;
                    float r = bgR[i], g = bgG[i], b = bgB[i];
                    if (sunA[i] > 0) {
                        float t = Clamp(((y + oy) - (sY - sR)) / (2f * sR));
                        float[] sc = ViceRecolor.Ramp(t, new float[] { 0f, 0.5f, 1f }, new int[] { 0xE3B23F, 0xDD6A3A, 0xCC2A80 });
                        r += (sc[0] - r) * sunA[i]; g += (sc[1] - g) * sunA[i]; b += (sc[2] - b) * sunA[i];
                    }
                    if (lineA[i] > 0) { r += (line[0] - r) * lineA[i]; g += (line[1] - g) * lineA[i]; b += (line[2] - b) * lineA[i]; }
                    if (glow != null) {
                        float ga = Math.Min(1f, glow[i] * 2.0f) * glowK;
                        r += (pink[0] - r) * ga; g += (pink[1] - g) * ga; b += (pink[2] - b) * ga;
                    }
                    float sa = Math.Min(1f, snake[i] * kA + mist[i] * kM) * snakeVis;
                    r += (ghost[0] - r) * sa; g += (ghost[1] - g) * sa; b += (ghost[2] - b) * sa;
                    if (halo != null) {
                        float ha = Math.Min(1f, halo[i] * 1.2f) * 0.30f * (1 - figA[i]);
                        r += (pink[0] - r) * ha; g += (pink[1] - g) * ha; b += (pink[2] - b) * ha;
                    }
                    if (toLogo > 0) {
                        int lp = logoPx[i];
                        r += (((lp >> 16) & 255) - r) * toLogo; g += (((lp >> 8) & 255) - g) * toLogo; b += ((lp & 255) - b) * toLogo;
                    }
                    // Over the disc's edge colour outside it (the player clips the frame to the disc).
                    float al = discA[i];
                    oR[i] = edgeC[0] + (r - edgeC[0]) * al; oG[i] = edgeC[1] + (g - edgeC[1]) * al; oB[i] = edgeC[2] + (b - edgeC[2]) * al;
                }
            int[] outPx = new int[n2];
            for (int i = 0; i < n2; i++)
                outPx[i] = (255 << 24) | ((int)Math.Round(Math.Min(255f, oR[i])) << 16) | ((int)Math.Round(Math.Min(255f, oG[i])) << 8) | (int)Math.Round(Math.Min(255f, oB[i]));
            using (Bitmap full = new Bitmap(side, side, PixelFormat.Format32bppArgb)) {
                BitmapData od = full.LockBits(new Rectangle(0, 0, side, side), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                System.Runtime.InteropServices.Marshal.Copy(outPx, 0, od.Scan0, n2);
                full.UnlockBits(od);
                using (Bitmap small = ViceRecolor.Resize(full, frameSide))
                    small.Save(Path.Combine(outDir, f.ToString("000") + ".jpg"), jpg, ep);
            }
        }
        return string.Format("{0} frames, {1}x{1}", frames, frameSide);
    }

    // A sheet of every `every`-th frame (and the last), `cell` pixels each, `cols` across.
    public static void Sheet(string dir, int every, int cell, int cols, string path) {
        string[] files = Directory.GetFiles(dir, "*.jpg");
        Array.Sort(files);
        System.Collections.Generic.List<string> pick = new System.Collections.Generic.List<string>();
        for (int i = 0; i < files.Length; i += every) pick.Add(files[i]);
        if (pick[pick.Count - 1] != files[files.Length - 1]) pick.Add(files[files.Length - 1]);
        int rows = (pick.Count + cols - 1) / cols;
        using (Bitmap sheet = new Bitmap(cols * cell, rows * cell))
        using (Graphics g = Graphics.FromImage(sheet)) {
            g.Clear(Color.Black);
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            for (int i = 0; i < pick.Count; i++)
                using (Image im = Image.FromFile(pick[i])) {
                    g.DrawImage(im, (i % cols) * cell, (i / cols) * cell, cell, cell);
                    g.DrawString(Path.GetFileNameWithoutExtension(pick[i]), SystemFonts.DefaultFont, Brushes.White, (i % cols) * cell + 2, (i / cols) * cell + 2);
                }
            sheet.Save(path, ImageFormat.Png);
        }
    }
}
