using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

// Recolors the ink drawing (dark lines on white) for the logo: a round purple disc, the snake a
// faint pale ghost with a mist round its lines, Sisyphus in cyan lines, the boulder a sunset sun,
// a pink glow round the figure, transparent outside the disc.
public static class ViceRecolor {
    internal static float Lum(Color c) { return 0.299f * c.R + 0.587f * c.G + 0.114f * c.B; }

    internal static float[] Mix(float[] a, float[] b, float t) {
        return new float[] { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t };
    }
    internal static float[] Hex(int v) { return new float[] { (v >> 16) & 255, (v >> 8) & 255, v & 255 }; }
    internal static float[] Ramp(float t, float[] at, int[] cols) {
        if (t <= at[0]) return Hex(cols[0]);
        for (int i = 1; i < at.Length; i++)
            if (t <= at[i]) return Mix(Hex(cols[i - 1]), Hex(cols[i]), (t - at[i - 1]) / (at[i] - at[i - 1]));
        return Hex(cols[cols.Length - 1]);
    }

    // Box blur of a float plane, three passes each way.
    internal static float[] Blur(float[] p, int w, int h, int r) {
        float[] a = (float[])p.Clone(), b = new float[p.Length];
        for (int pass = 0; pass < 3; pass++) {
            for (int y = 0; y < h; y++) {
                float s = 0; int n = 0;
                for (int x = -r; x < w + r; x++) {
                    int add = x + r, sub = x - r - 1;
                    if (add < w) { s += a[y * w + add]; n++; }
                    if (sub >= 0) { s -= a[y * w + sub]; n--; }
                    if (x >= 0 && x < w) b[y * w + x] = s / Math.Max(n, 1);
                }
            }
            for (int x = 0; x < w; x++) {
                float s = 0; int n = 0;
                for (int y = -r; y < h + r; y++) {
                    int add = y + r, sub = y - r - 1;
                    if (add < h) { s += b[add * w + x]; n++; }
                    if (sub >= 0) { s -= b[sub * w + x]; n--; }
                    if (y >= 0 && y < h) a[y * w + x] = s / Math.Max(n, 1);
                }
            }
        }
        return a;
    }

    // Returns the picture, square, cropped round the ring with a margin for the glow.
    public static Bitmap Make(string source, int scale) { return Make(source, scale, false, 0); }

    // soft: the disc faint and fading out toward its edge instead of ending sharp (the launcher's
    // settled logo, merging with the window's background); the lines keep their full strength.
    // part (soft only): 0 all of it; 1 all but the boulder (the disc's colour where it was); 2 the
    // boulder alone, with its glow. Parts 1 and 2 laid over each other give about the whole.
    public static Bitmap Make(string source, int scale, bool soft, int part) {
        Bitmap src0 = new Bitmap(source);
        int w = src0.Width * scale, h = src0.Height * scale;
        Bitmap src = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        using (Graphics g = Graphics.FromImage(src)) {
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.DrawImage(src0, 0, 0, w, h);
        }
        float[] lum = new float[w * h];
        BitmapData d = src.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        int[] raw = new int[w * h];
        System.Runtime.InteropServices.Marshal.Copy(d.Scan0, raw, 0, raw.Length);
        src.UnlockBits(d);
        for (int i = 0; i < raw.Length; i++) lum[i] = Lum(Color.FromArgb(raw[i]));

        // Light pixels, and the drawing's bounds (dark pixels).
        bool[] light = new bool[w * h];
        int x0 = w, y0 = h, x1 = 0, y1 = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int i = y * w + x;
                light[i] = lum[i] > 150;
                if (lum[i] < 110) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
            }
        // Stray marks far from the ring (the paper's specks) narrow nothing: the ring's bounds are
        // taken from the rows and columns holding a fair share of dark pixels.
        int[] colDark = new int[w], rowDark = new int[h];
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (lum[y * w + x] < 110) { colDark[x]++; rowDark[y]++; }
        x0 = 0; while (x0 < w && colDark[x0] < 3 * scale) x0++;
        x1 = w - 1; while (x1 > 0 && colDark[x1] < 3 * scale) x1--;
        y0 = 0; while (y0 < h && rowDark[y0] < 3 * scale) y0++;
        y1 = h - 1; while (y1 > 0 && rowDark[y1] < 3 * scale) y1--;
        int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;

        // Regions of light pixels: 0 = outside (from the corners), 1 = inside the ring (from the
        // centre), 2.. = enclosed areas (scales, the boulder, eyes).
        int[] label = new int[w * h];
        for (int i = 0; i < label.Length; i++) label[i] = -1;
        List<int> sizes = new List<int>();
        Queue<int> q = new Queue<int>();
        Func<int, int, int> fill = (start, lab) => {
            int n = 0;
            if (!light[start] || label[start] != -1) return 0;
            label[start] = lab; q.Enqueue(start);
            while (q.Count > 0) {
                int i = q.Dequeue(); n++;
                int x = i % w, y = i / w;
                if (x > 0 && light[i - 1] && label[i - 1] == -1) { label[i - 1] = lab; q.Enqueue(i - 1); }
                if (x < w - 1 && light[i + 1] && label[i + 1] == -1) { label[i + 1] = lab; q.Enqueue(i + 1); }
                if (y > 0 && light[i - w] && label[i - w] == -1) { label[i - w] = lab; q.Enqueue(i - w); }
                if (y < h - 1 && light[i + w] && label[i + w] == -1) { label[i + w] = lab; q.Enqueue(i + w); }
            }
            return n;
        };
        fill(0, 0); fill(w - 1, 0); fill((h - 1) * w, 0); fill(h * w - 1, 0);
        sizes.Add(0);
        // The centre may sit on a line: the nearest light pixel to it.
        int ci = cy * w + cx;
        for (int r = 0; r < 40 * scale && !light[ci]; r++) ci = cy * w + cx + r;
        sizes.Add(fill(ci, 1));
        int next = 2;
        for (int i = 0; i < label.Length; i++)
            if (light[i] && label[i] == -1) { sizes.Add(fill(i, next)); next++; }

        // Every dark pixel takes the region of the nearest light pixel (rings outward).
        int[] near = (int[])label.Clone();
        Queue<int> grow = new Queue<int>();
        for (int i = 0; i < near.Length; i++) if (near[i] >= 0) grow.Enqueue(i);
        while (grow.Count > 0) {
            int i = grow.Dequeue(); int x = i % w, y = i / w;
            if (x > 0 && near[i - 1] < 0) { near[i - 1] = near[i]; grow.Enqueue(i - 1); }
            if (x < w - 1 && near[i + 1] < 0) { near[i + 1] = near[i]; grow.Enqueue(i + 1); }
            if (y > 0 && near[i - w] < 0) { near[i - w] = near[i]; grow.Enqueue(i - w); }
            if (y < h - 1 && near[i + w] < 0) { near[i + w] = near[i]; grow.Enqueue(i + w); }
        }

        // This drawing's measures, in source pixels: the ring's centre and edges, the boulder.
        int cxs = 310, cys = 324, rInS = 168, rOutS = 212, bxS = 406, byS = 403, brS = 53;
        cx = cxs * scale; cy = cys * scale;
        int rIn = rInS * scale, rOut = rOutS * scale, bx = bxS * scale, by = byS * scale, br = brS * scale;
        int disc = rOut + 14 * scale;

        // The figure: Sisyphus and the boulder, inside the ring's inner edge, lower right.
        bool[] fig = new bool[w * h];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                double dx = x - cx, dy = y - cy;
                fig[y * w + x] = y > 335 * scale && x > 275 * scale && x < 466 * scale && Math.Sqrt(dx * dx + dy * dy) < 161 * scale;
            }
        float[] figA = new float[w * h];
        float[] ghostA = new float[w * h];
        float[] outR = new float[w * h], outG = new float[w * h], outB = new float[w * h], outA = new float[w * h];
        float[] discW = new float[w * h];           // how much of each pixel's colour is the disc's own
        float[] discA = soft ? new float[w * h] : null;
        float[] rockOf = new float[w * h];
        float[] ghost = Hex(0xE8F8FF), line = Hex(0x1FA9C2), edgeC = Hex(0x1A0833), mid = Hex(0x3A0F6E);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int i = y * w + x;
                double dx = x - cx, dy = y - cy;
                float rr = (float)Math.Sqrt(dx * dx + dy * dy);
                float[] c = Mix(mid, edgeC, (float)Math.Pow(Math.Min(1f, rr / disc), 1.6));
                float a = Math.Max(0f, Math.Min(1f, (215f - lum[i]) / 150f));
                double rdx = x - bx, rdy = y - by;
                float rockA = Math.Max(0f, Math.Min(1f, (float)((br - Math.Sqrt(rdx * rdx + rdy * rdy)) / (1.5 * scale))));
                rockOf[i] = rockA;
                if (part == 1) rockA = 0;
                if (rockA > 0) {
                    float t = Math.Max(0f, Math.Min(1f, (float)(y - (by - br)) / (2f * br)));
                    float[] sun = Ramp(t, new float[] { 0f, 0.5f, 1f }, new int[] { 0xE3B23F, 0xDD6A3A, 0xCC2A80 });
                    c = Mix(Mix(c, sun, rockA), line, a);
                    figA[i] = Math.Max(rockA, a);
                    discW[i] = (1 - rockA) * (1 - a);
                } else if (part == 2 || (part == 1 && rockOf[i] > 0)) {
                    discW[i] = 1;
                } else if (fig[i]) {
                    c = Mix(c, line, a);
                    figA[i] = a;
                    discW[i] = 1 - a;
                } else {
                    ghostA[i] = a;
                    discW[i] = 1;
                }
                float al = Math.Max(0f, Math.Min(1f, (disc - rr) / (2f * scale)));
                outR[i] = c[0]; outG[i] = c[1]; outB[i] = c[2]; outA[i] = al;
            }
        // The snake: a faint pale ghost, a mist around its lines.
        float[] mist = Blur(ghostA, w, h, 3 * scale);
        for (int i = 0; i < ghostA.Length; i++) {
            float ga = Math.Min(1f, ghostA[i] * 0.20f + mist[i] * 0.12f);
            if (ga <= 0) continue;
            outR[i] += (ghost[0] - outR[i]) * ga; outG[i] += (ghost[1] - outG[i]) * ga; outB[i] += (ghost[2] - outB[i]) * ga;
            discW[i] *= 1 - ga;
        }
        // Soft: the disc's own colour is taken out where its alpha drops (full in the middle, none at the
        // edge), what was drawn over it stays.
        if (soft)
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int i = y * w + x;
                    double dx = x - cx, dy = y - cy;
                    float rr = (float)Math.Sqrt(dx * dx + dy * dy);
                    float t = Math.Max(0f, Math.Min(1f, (rr / disc - 0.15f) / 0.8f));
                    float b = part == 2 ? 0f : 0.55f * (1 - t * t * (3 - 2 * t));
                    discA[i] = b;
                }
        // A pink glow round the figure.
        float[] halo = Blur(figA, w, h, 4 * scale);
        float[] pink = Hex(0xFF2E97);
        for (int i = 0; i < halo.Length; i++) {
            float ga = Math.Min(1f, halo[i] * 1.2f) * 0.30f * (1 - figA[i]);
            if (ga <= 0) continue;
            outR[i] += (pink[0] - outR[i]) * ga; outG[i] += (pink[1] - outG[i]) * ga; outB[i] += (pink[2] - outB[i]) * ga;
            discW[i] *= 1 - ga;
        }

        int side = 2 * disc + 2 * scale;
        int ox = cx - side / 2, oy = cy - side / 2;
        Bitmap res = new Bitmap(side, side, PixelFormat.Format32bppArgb);
        int[] px = new int[side * side];
        for (int y = 0; y < side; y++)
            for (int x = 0; x < side; x++) {
                int sx = ox + x, sy = oy + y;
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                int i = sy * w + sx;
                float r = outR[i], g = outG[i], bl = outB[i], al = outA[i];
                if (soft) {
                    double dx = sx - cx, dy = sy - cy;
                    float[] dc = Mix(mid, edgeC, (float)Math.Pow(Math.Min(1f, Math.Sqrt(dx * dx + dy * dy) / disc), 1.6));
                    float keep = discW[i] * (1 - discA[i]);
                    al = Math.Min(al, 1 - keep);
                    if (al <= 0.002f) continue;
                    r = Math.Max(0, Math.Min(255, (r - dc[0] * keep) / al)); g = Math.Max(0, Math.Min(255, (g - dc[1] * keep) / al)); bl = Math.Max(0, Math.Min(255, (bl - dc[2] * keep) / al));
                }
                int A = (int)Math.Round(al * 255);
                px[y * side + x] = (A << 24) | ((int)Math.Round(r) << 16) | ((int)Math.Round(g) << 8) | (int)Math.Round(bl);
            }
        BitmapData od = res.LockBits(new Rectangle(0, 0, side, side), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(px, 0, od.Scan0, px.Length);
        res.UnlockBits(od);
        return res;
    }

    // The snake's head and the stretch of its body behind it, cut out of the logo as Make colours it and
    // turned to face left: for the launcher's ride, waiting at the road's end with its mouth open. The
    // tail it bites is taken out of its mouth (its inside drawn where the tail lay) and off past the
    // mouth's opening; the body runs on round the ring from the head as far as its lower left. `mouth`:
    // the middle of the mouth, in the picture's pixels.
    public static Bitmap MakeHead(string source, int scale, out PointF mouth) {
        // In the drawing's pixels: past the mouth's opening (the line the tail came in by), paper; where
        // the tail lay in the mouth, ink, as the rest of the mouth's inside.
        PointF[] beyond = { new PointF(358, 136), new PointF(440, 136), new PointF(440, 224), new PointF(350, 224), new PointF(347, 195) };
        PointF[] inside = { new PointF(328, 158), new PointF(358, 145), new PointF(347, 195), new PointF(328, 192) };
        Bitmap ink;
        using (Bitmap ink0 = new Bitmap(source)) {
            ink = new Bitmap(ink0.Width, ink0.Height, PixelFormat.Format32bppArgb);
            using (Graphics g = Graphics.FromImage(ink)) {
                g.DrawImage(ink0, 0, 0, ink0.Width, ink0.Height);
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.FillPolygon(Brushes.White, beyond);
                g.FillPolygon(Brushes.Black, inside);
            }
        }
        string tmp = Path.Combine(Path.GetTempPath(), "vicious-head-" + Guid.NewGuid().ToString("N") + ".png");
        ink.Save(tmp, ImageFormat.Png);
        Bitmap logo;
        try { logo = Make(tmp, scale); } finally { File.Delete(tmp); }

        // The snake's outline: everything but the paper reached from outside the ring or from its middle.
        int w = ink.Width * scale, h = ink.Height * scale;
        Bitmap up = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        using (Graphics g = Graphics.FromImage(up)) {
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.DrawImage(ink, 0, 0, w, h);
        }
        ink.Dispose();
        int[] raw = new int[w * h];
        BitmapData d = up.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(d.Scan0, raw, 0, raw.Length);
        up.UnlockBits(d); up.Dispose();
        bool[] light = new bool[w * h], paper = new bool[w * h];
        for (int i = 0; i < raw.Length; i++) light[i] = Lum(Color.FromArgb(raw[i])) > 150;
        Queue<int> q = new Queue<int>();
        int cx = 310 * scale, cy = 324 * scale;
        int ci = cy * w + cx;
        for (int r = 0; r < 40 * scale && !light[ci]; r++) ci = cy * w + cx + r;
        foreach (int seed in new[] { 0, w - 1, (h - 1) * w, h * w - 1, ci })
            if (light[seed] && !paper[seed]) { paper[seed] = true; q.Enqueue(seed); }
        while (q.Count > 0) {
            int i = q.Dequeue(), x = i % w, y = i / w;
            if (x > 0 && light[i - 1] && !paper[i - 1]) { paper[i - 1] = true; q.Enqueue(i - 1); }
            if (x < w - 1 && light[i + 1] && !paper[i + 1]) { paper[i + 1] = true; q.Enqueue(i + 1); }
            if (y > 0 && light[i - w] && !paper[i - w]) { paper[i - w] = true; q.Enqueue(i - w); }
            if (y < h - 1 && light[i + w] && !paper[i + w]) { paper[i + w] = true; q.Enqueue(i + w); }
        }
        // Kept: the head (and its tongue, hanging below), and the body round the ring from the head to
        // its lower left, in the drawing's pixels.
        float[] keep = new float[w * h];
        int bx0 = w, by0 = h, bx1 = 0, by1 = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int i = y * w + x;
                if (paper[i]) continue;
                float sx = (float)x / scale, sy = (float)y / scale;
                double dx = sx - 310, dy = sy - 324, rr = Math.Sqrt(dx * dx + dy * dy), th = Math.Atan2(dy, dx) * 180 / Math.PI;
                bool head = sx >= 280 && sy >= 96 && ((sx <= 362 && sy <= 230) || (sx <= 385 && sy > 230 && sy <= 300));
                bool body = rr >= 130 && rr <= 226 && (th <= -95 || th >= 145);
                if (!head && !body) continue;
                keep[i] = 1;
                if (x < bx0) bx0 = x; if (x > bx1) bx1 = x; if (y < by0) by0 = y; if (y > by1) by1 = y;
            }
        float[] soft = Blur(keep, w, h, 1);

        // The logo's own colours inside the outline, turned to face left.
        int side = logo.Width, ox = cx - side / 2, oy = cy - side / 2;
        int[] lp = new int[side * side];
        BitmapData ld = logo.LockBits(new Rectangle(0, 0, side, side), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(ld.Scan0, lp, 0, lp.Length);
        logo.UnlockBits(ld); logo.Dispose();
        bx0 -= 2; by0 -= 2; bx1 += 2; by1 += 2;
        int ow = bx1 - bx0 + 1, oh = by1 - by0 + 1;
        int[] px = new int[ow * oh];
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++) {
                int sx = bx1 - x, sy = by0 + y;
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                float m = soft[sy * w + sx];
                int lx = sx - ox, ly = sy - oy;
                if (m <= 0.004f || lx < 0 || ly < 0 || lx >= side || ly >= side) continue;
                int c = lp[ly * side + lx];
                int A = (int)Math.Round(((c >> 24) & 255) * Math.Min(1f, m));
                if (A == 0) continue;
                px[y * ow + x] = (A << 24) | (c & 0xFFFFFF);
            }
        Bitmap res = new Bitmap(ow, oh, PixelFormat.Format32bppArgb);
        BitmapData od = res.LockBits(new Rectangle(0, 0, ow, oh), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(px, 0, od.Scan0, px.Length);
        res.UnlockBits(od);
        mouth = new PointF(bx1 - 338 * scale, 185 * scale - by0);
        return res;
    }

    public static Bitmap Resize(Bitmap b, int side) {
        Bitmap r = new Bitmap(side, side, PixelFormat.Format32bppArgb);
        using (Graphics g = Graphics.FromImage(r)) {
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.CompositingQuality = CompositingQuality.HighQuality;
            g.DrawImage(b, 0, 0, side, side);
        }
        return r;
    }

    // An .ico of PNG images, one per size.
    public static void WriteIco(Bitmap b, int[] sides, string path) {
        List<byte[]> pngs = new List<byte[]>();
        foreach (int s in sides) {
            using (Bitmap r = Resize(b, s)) using (MemoryStream m = new MemoryStream()) { r.Save(m, ImageFormat.Png); pngs.Add(m.ToArray()); }
        }
        using (FileStream f = File.Create(path)) using (BinaryWriter o = new BinaryWriter(f)) {
            o.Write((short)0); o.Write((short)1); o.Write((short)sides.Length);
            int offset = 6 + 16 * sides.Length;
            for (int i = 0; i < sides.Length; i++) {
                o.Write((byte)(sides[i] >= 256 ? 0 : sides[i])); o.Write((byte)(sides[i] >= 256 ? 0 : sides[i]));
                o.Write((byte)0); o.Write((byte)0); o.Write((short)1); o.Write((short)32);
                o.Write(pngs[i].Length); o.Write(offset);
                offset += pngs[i].Length;
            }
            foreach (byte[] p in pngs) o.Write(p);
        }
    }
}
