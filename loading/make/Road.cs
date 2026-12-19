using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;

// The launcher's landscape, built round the logo (which sits behind it, its boulder the setting sun
// on the horizon), in layers the launcher moves apart. Each at twice the launcher's size, transparent where it shows nothing:
//   Sea:   a sunset haze above the horizon, the sea below it, the sun's glitter under the boulder.
//   Waves: the sea's ripples, wider than the window and repeating (they drift, and slide by during
//          the ride).
//   Far:   low islets with palms and a long bridge on the left, the city's towers on the right, all on
//          the horizon.
//   Road:  the foreground, side on, far longer than the window (it scrolls, repeating while the game
//          gets ready): the snake's body as the road the riders follow, across islets joined by
//          bridges on piers (power poles, palms, guardrails, houses), to a drawbridge whose one leaf
//          (drawn by the launcher, to move) stands open over the water: there the road ends. Its side
//          shows the snake's scales.
public static class ViceRoad {
    static Random rnd;
    static Color C(int a, int r, int g, int b) { return Color.FromArgb(a, r, g, b); }
    static Graphics Open(Bitmap b) { Graphics g = Graphics.FromImage(b); g.SmoothingMode = SmoothingMode.AntiAlias; return g; }

    // w x h is the whole launcher; the horizon at `horizon`, the boulder's centre across at `sunX`; the sun's
    // glitter drawn at `glitter` of its full strength (the launcher plays the bright glints over it).
    public static Bitmap Sea(int w, int h, float horizon, float sunX, float glitter) {
        rnd = new Random(11);
        Bitmap art = new Bitmap(w, h, PixelFormat.Format32bppArgb), neon = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        Graphics g = Open(art), n = Open(neon);
        float yh = horizon;
        using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, yh - 120), new PointF(0, yh + 1), C(0, 255, 46, 151), C(80, 255, 46, 151)))
            g.FillRectangle(b, 0, yh - 120, w, 121);
        using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, yh), new PointF(0, h), C(255, 44, 70, 128), C(255, 11, 12, 40)))
            g.FillRectangle(b, 0, yh, w, h - yh);
        // The sun's glitter: broken strokes under the boulder, wider and pinker toward the viewer.
        for (float y = yh + 3; y < h; y += 5 + (y - yh) * 0.025f) {
            float d = (y - yh) / (h - yh), half = 10 + d * 120;
            int a = (int)(235 * glitter * (1 - d * 0.7f));
            for (int k = 0; k < 3; k++) {
                float xx = sunX + (float)(rnd.NextDouble() - 0.5) * 2 * half, l = half * (0.15f + (float)rnd.NextDouble() * 0.35f);
                Color c = d < 0.35f ? C(a, 242, 182, 72) : d < 0.7f ? C(a, 236, 112, 84) : C(a, 214, 52, 132);
                using (Pen p = new Pen(c, 1.6f + d * 2.4f)) n.DrawLine(p, xx - l / 2, y, xx + l / 2, y);
            }
        }
        using (Pen p = new Pen(C(150, 0, 229, 255), 1.6f)) n.DrawLine(p, 0, yh, w, yh);
        g.Dispose(); n.Dispose();
        return Compose(art, neon, 3);
    }

    // The sea's ripples over a band `h` high (its top the horizon), longer toward the viewer; the same
    // every `period` across, so the band can slide on without end.
    public static Bitmap Waves(int w, int h, int period) {
        rnd = new Random(3);
        Bitmap neon = new Bitmap(w, h, PixelFormat.Format32bppArgb), art = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        Graphics n = Open(neon);
        int count = 600 * period / w + 1;
        for (int k = 0; k < count; k++) {
            float d = (float)Math.Pow(rnd.NextDouble(), 1.3), y = 3 + d * (h - 4);
            float x = (float)rnd.NextDouble() * period, l = 5 + rnd.Next(10) + d * 46;
            using (Pen p = new Pen(C(36 + rnd.Next(70), 0, 229, 255), 0.8f + d * 1.4f))
                for (float xx = x - period; xx < w; xx += period) n.DrawLine(p, xx, y, xx + l, y);
        }
        n.Dispose();
        return Compose(art, neon, 3);
    }

    // On the horizon: the islets on the left (up to `islandsTo`), the towers from `x0` to the right
    // edge; the picture ends just under the horizon.
    public static Bitmap Far(int w, float horizon, float islandsTo, float towersFrom) {
        int h = (int)Math.Ceiling(horizon) + 2;
        Bitmap art = new Bitmap(w, h, PixelFormat.Format32bppArgb), neon = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        Graphics g = Open(art), n = Open(neon);
        float yh = horizon;
        rnd = new Random(11);
        // The islets: low, with palms and a few houses, a long bridge between them.
        float[][] far = { new float[] { 0.06f, 0.32f }, new float[] { 0.50f, 0.70f }, new float[] { 0.82f, 1.00f } };
        foreach (float[] f in far) { f[0] *= islandsTo / w; f[1] *= islandsTo / w; }
        Color dim = C(255, 52, 28, 84);
        using (Pen deck = new Pen(dim, 3f), pier = new Pen(dim, 1.6f))
            for (int k = 0; k + 1 < far.Length; k++) {
                float a = far[k][1] * w, b2 = far[k + 1][0] * w;
                g.DrawLine(deck, a - 4, yh - 12, b2 + 4, yh - 12);
                for (float x = a + 10; x < b2; x += 20) g.DrawLine(pier, x, yh - 12, x, yh);
            }
        foreach (float[] i in far) {
            float x0 = i[0] * w, x1 = i[1] * w;
            using (SolidBrush b = new SolidBrush(dim))
                g.FillPolygon(b, new[] { new PointF(x0 - 16, yh + 1), new PointF(x0 + 8, yh - 12), new PointF(x1 - 8, yh - 13), new PointF(x1 + 16, yh + 1) });
            for (float x = x0 + 12; x < x1 - 8; x += 26 + rnd.Next(22)) SmallPalm(g, x, yh - 12, 22 + rnd.Next(16), rnd.Next(2) == 0 ? -1 : 1, dim);
            using (SolidBrush b = new SolidBrush(dim)) g.FillRectangle(b, x0 + (x1 - x0) * 0.45f, yh - 24, 14, 12);
            using (SolidBrush b = new SolidBrush(C(200, 255, 200, 110))) n.FillRectangle(b, x0 + (x1 - x0) * 0.45f + 4, yh - 20, 3, 3);
        }
        rnd = new Random(5);
        for (int row = 0; row < 2; row++) {
            float sx = towersFrom + row * 14;
            while (sx < w) {
                float f = (sx - towersFrom) / (w - towersFrom);
                float bw = 14 + rnd.Next(30), bh = (44 + rnd.Next(110)) * (row == 0 ? 1.2f : 1f) * (0.55f + 0.8f * (float)Math.Sin(Math.Min(1f, f * 1.25f) * Math.PI * 0.6));
                Color body = row == 0 ? C(170, 92, 52, 140) : C(255, 50, 26, 88);
                using (SolidBrush b = new SolidBrush(body)) {
                    g.FillRectangle(b, sx, yh - bh, bw, bh + 1);
                    if (rnd.Next(4) == 0) g.FillRectangle(b, sx + bw / 2 - 2, yh - bh - 18, 4, 18);
                    else if (rnd.Next(5) == 0) g.FillPolygon(b, new[] { new PointF(sx, yh - bh), new PointF(sx + bw / 2, yh - bh - 14), new PointF(sx + bw, yh - bh) });
                }
                if (row == 1) {
                    for (float wy = yh - bh + 7; wy < yh - 5; wy += 8)
                        for (float wx = sx + 4; wx < sx + bw - 4; wx += 7)
                            if (rnd.Next(5) == 0)
                                using (SolidBrush b = new SolidBrush(rnd.Next(3) == 0 ? C(180, 255, 46, 151) : rnd.Next(2) == 0 ? C(160, 0, 229, 255) : C(160, 255, 210, 120)))
                                    n.FillRectangle(b, wx, wy, 2.4f, 2.4f);
                    if (rnd.Next(6) == 0) using (Pen p = new Pen(C(200, 255, 46, 151), 2f)) n.DrawLine(p, sx, yh - bh, sx + bw, yh - bh);
                }
                sx += bw + (row == 0 ? rnd.Next(14) : rnd.Next(4));
            }
        }
        g.Dispose(); n.Dispose();
        return Compose(art, neon, 3);
    }

    // w x h is the strip; the road's top at `deckTop`, the water line under it at `water`. Places along
    // it are in the launcher's units, `unit` pixels each: the islets as (start, end, look) triples (an
    // islet of the same look is drawn the same wherever it is, so the road can repeat), and the hinge
    // of the drawbridge's one leaf, where the road ends (the leaf itself is the launcher's, to move).
    public static Bitmap Road(int w, int h, float deckTop, float water, float unit, float[] isletsAt, float hinge) {
        float yd = deckTop, ywl = water, deck = 13f, u = unit;
        Bitmap art = new Bitmap(w, h, PixelFormat.Format32bppArgb), neon = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        Graphics g = Open(art), n = Open(neon);
        List<float[]> islets = new List<float[]>();
        for (int k = 0; k + 2 < isletsAt.Length; k += 3) islets.Add(new[] { isletsAt[k] * u, isletsAt[k + 1] * u, isletsAt[k + 2] });
        float end = hinge * u;
        List<float> poles = new List<float>();
        List<float[]> palms = new List<float[]>();

        // Islets: a sandy mound from the water up to the road, brush on top, behind the road; palms,
        // power poles; houses on the islets of look 2.
        foreach (float[] i in islets) {
            Random r = new Random(100 + (int)i[2]);
            float x0 = i[0], x1 = i[1];
            PointF[] land = { new PointF(x0 - 22, ywl), new PointF(x0 + 6, yd + deck), new PointF(x1 - 6, yd + deck), new PointF(x1 + 22, ywl) };
            using (LinearGradientBrush b = new LinearGradientBrush(new PointF(0, yd), new PointF(0, ywl + 1), C(255, 150, 104, 120), C(255, 96, 60, 96))) g.FillPolygon(b, land);
            using (Pen p = new Pen(C(190, 210, 250, 255), 1.6f)) n.DrawLine(p, land[0].X - 8, ywl, land[3].X + 8, ywl);
            using (SolidBrush sb = new SolidBrush(C(60, 150, 104, 120))) g.FillRectangle(sb, land[0].X + 6, ywl + 3, land[3].X - land[0].X - 12, 7);
            for (float x = x0 + 4; x < x1 - 4; x += 6 + r.Next(8)) {
                float rr = 6 + r.Next(10);
                using (SolidBrush b = new SolidBrush(C(255, 26 + r.Next(16), 86 + r.Next(30), 84 + r.Next(20)))) g.FillEllipse(b, x - rr, yd - rr * 0.9f, rr * 2, rr * 1.6f);
                if (r.Next(3) == 0) using (SolidBrush b = new SolidBrush(C(255, 60, 130, 110))) g.FillEllipse(b, x - rr * 0.5f, yd - rr * 0.85f, rr, rr * 0.6f);
            }
            if (i[2] == 2)
                for (int k = 0; k < 3; k++) {
                    float x = x0 + 60 + k * 50, bw = 22 + r.Next(8), bh = 16 + r.Next(8);
                    using (SolidBrush b = new SolidBrush(C(255, 70, 46, 96))) g.FillRectangle(b, x, yd - bh, bw, bh);
                    using (SolidBrush b = new SolidBrush(C(255, 110, 60, 110))) g.FillPolygon(b, new[] { new PointF(x - 3, yd - bh), new PointF(x + bw / 2, yd - bh - 9), new PointF(x + bw + 3, yd - bh) });
                    using (SolidBrush b = new SolidBrush(C(230, 255, 196, 90))) n.FillRectangle(b, x + 5, yd - bh + 5, 4, 4);
                }
            for (float x = x0 + 18; x < x1 - 10; x += 52) poles.Add(x);
            for (float x = x0 + 34 + r.Next(20); x < x1 - 14; x += 46 + r.Next(40)) palms.Add(new[] { x, 34 + r.Next(30), r.Next(2) == 0 ? -1 : 1 });
        }
        foreach (float[] pm in palms) Palm(g, pm[0], yd, pm[1], (int)pm[2]);
        float top = yd - 70f;
        using (Pen pole = new Pen(C(255, 110, 76, 90), 3f), arm = new Pen(C(255, 110, 76, 90), 2f), wire = new Pen(C(180, 190, 160, 215), 0.9f)) {
            for (int k = 0; k < poles.Count; k++) {
                g.DrawLine(pole, poles[k], yd, poles[k], top);
                g.DrawLine(arm, poles[k] - 8, top + 4, poles[k] + 8, top + 4);
                if (k + 1 < poles.Count && poles[k + 1] - poles[k] < 60)
                    for (int c = -1; c <= 1; c += 2) {
                        float a = poles[k] + c * 7, b2 = poles[k + 1] + c * 7;
                        g.DrawBezier(wire, a, top + 4, a + (b2 - a) / 3, top + 13, a + 2 * (b2 - a) / 3, top + 13, b2, top + 4);
                    }
            }
        }
        // Bridges between the islets and from the last one to the drawbridge: piers down to the water
        // with their foam and a short reflection, a girder, a low wall along the deck.
        List<float[]> spans = new List<float[]>();
        for (int k = 0; k + 1 < islets.Count; k++) spans.Add(new[] { islets[k][1] - 2, islets[k + 1][0] + 2 });
        spans.Add(new[] { islets[islets.Count - 1][1] - 2, end });
        foreach (float[] sp in spans) {
            float x0 = sp[0], x1 = sp[1];
            using (SolidBrush b = new SolidBrush(C(255, 60, 44, 96))) {
                for (float x = x0 + 22; x < x1 - 12; x += 40) g.FillRectangle(b, x, yd + deck, 6, ywl - yd - deck);
                g.FillRectangle(b, x0, yd + deck, x1 - x0, 5);
            }
            using (SolidBrush r = new SolidBrush(C(90, 60, 44, 96)))
                for (float x = x0 + 22; x < x1 - 12; x += 40) g.FillRectangle(r, x, ywl + 2, 6, 8);
            using (Pen p = new Pen(C(160, 210, 250, 255), 1.4f), rim = new Pen(C(70, 0, 229, 255), 1f))
                for (float x = x0 + 22; x < x1 - 12; x += 40) { n.DrawLine(p, x - 4, ywl, x + 10, ywl); n.DrawLine(rim, x + 6, yd + deck + 5, x + 6, ywl); }
            using (SolidBrush b = new SolidBrush(C(255, 100, 86, 140))) g.FillRectangle(b, x0, yd - 6, x1 - x0, 6);
            using (Pen p = new Pen(C(130, 159, 245, 255), 1f)) n.DrawLine(p, x0, yd - 6, x1, yd - 6);
        }
        // The drawbridge's heavy pier under the hinge, the tender's booth on it, the signal's post and
        // arm before it (the lights themselves are the launcher's). Past the hinge, only water.
        using (SolidBrush b = new SolidBrush(C(255, 50, 36, 80))) g.FillRectangle(b, end - 30, yd, 30, ywl - yd);
        using (Pen p = new Pen(C(255, 120, 96, 150), 1.4f)) g.DrawRectangle(p, end - 30, yd, 30, ywl - yd);
        using (Pen p = new Pen(C(170, 210, 250, 255), 1.6f)) n.DrawLine(p, end - 38, ywl, end + 8, ywl);
        using (SolidBrush b = new SolidBrush(C(255, 76, 60, 110))) g.FillRectangle(b, end - 64, yd - 30, 26, 24);
        using (SolidBrush b = new SolidBrush(C(255, 110, 80, 140))) g.FillRectangle(b, end - 67, yd - 34, 32, 5);
        using (SolidBrush b = new SolidBrush(C(230, 255, 210, 110))) n.FillRectangle(b, end - 58, yd - 24, 14, 7);
        float gx = end - 110;
        using (Pen p = new Pen(C(255, 120, 120, 140), 3f)) { g.DrawLine(p, gx, yd, gx, yd - 112); g.DrawLine(p, gx, yd - 110, gx + 44, yd - 110); }
        using (SolidBrush b = new SolidBrush(C(255, 30, 24, 44))) g.FillRectangle(b, gx + 14, yd - 108, 34, 18);
        // The road: the snake's body up to the hinge; scales along its side; a cyan edge.
        using (SolidBrush b = new SolidBrush(C(255, 42, 30, 64))) g.FillRectangle(b, 0, yd, end, deck);
        using (Pen p = new Pen(C(80, 232, 248, 255), 0.9f))
            for (float x = 0; x < end - 6; x += 6)
                for (int row = 0; row < 2; row++) g.DrawArc(p, x + row * 3, yd + 2.5f + row * 3.4f, 6, 4, 0, 180);
        using (Pen p = new Pen(C(255, 0, 229, 255), 2.2f)) n.DrawLine(p, 0, yd, end, yd);
        // Guardrails on the islets.
        foreach (float[] i in islets)
            using (Pen p = new Pen(C(255, 170, 170, 190), 1.4f), post = new Pen(C(255, 130, 130, 150), 1.2f)) {
                float x0 = i[0] + 6, x1 = i[1] - 6;
                g.DrawLine(p, x0, yd - 4, x1, yd - 4);
                for (float x = x0; x <= x1; x += 12) g.DrawLine(post, x, yd - 4, x, yd);
            }
        g.Dispose(); n.Dispose();
        return Compose(art, neon, 3);
    }

    static void Palm(Graphics g, float x, float yd, float tall, int lean) {
        using (Pen trunk = new Pen(C(255, 110, 76, 84), 2.6f))
            g.DrawBezier(trunk, x, yd, x + lean * 2, yd - tall / 3, x + lean * 6, yd - tall * 2 / 3, x + lean * 7, yd - tall);
        float tx = x + lean * 7, ty = yd - tall;
        using (Pen frond = new Pen(C(255, 44, 124, 100), 2.2f)) {
            float[] ang = { -170, -140, -110, -70, -40, -10 };
            foreach (float a in ang) {
                double r = a * Math.PI / 180;
                float ex = tx + (float)Math.Cos(r) * 15, ey = ty + (float)Math.Sin(r) * 7 + 7;
                g.DrawBezier(frond, tx, ty, tx + (float)Math.Cos(r) * 7, ty - 4, ex - (float)Math.Cos(r) * 2, ey - 3, ex, ey);
            }
        }
    }

    static void SmallPalm(Graphics g, float x, float y, float tall, int lean, Color c) {
        using (Pen trunk = new Pen(c, 1.8f)) g.DrawBezier(trunk, x, y, x + lean, y - tall / 3, x + lean * 3, y - tall * 2 / 3, x + lean * 4, y - tall);
        float tx = x + lean * 4, ty = y - tall;
        using (Pen frond = new Pen(c, 1.7f))
            foreach (float a in new float[] { -165, -125, -55, -15 }) {
                double r = a * Math.PI / 180;
                g.DrawBezier(frond, tx, ty, tx + (float)Math.Cos(r) * 5, ty - 3, tx + (float)Math.Cos(r) * 10, ty + 1, tx + (float)Math.Cos(r) * 11, ty + (float)Math.Sin(r) * 3 + 5);
            }
    }

    // The art with its neon lights on top, each light's glow blurred under it.
    static Bitmap Compose(Bitmap art, Bitmap neon, int blur) {
        int w = art.Width, h = art.Height;
        float[][] nc = Planes(neon), ac = Planes(art);
        float[][] glow = new float[4][];
        for (int c = 0; c < 4; c++) glow[c] = ViceRecolor.Blur(nc[c], w, h, blur);
        for (int i = 0; i < w * h; i++) {
            float la = nc[3][i] / 255f, ga = Math.Min(1f, glow[3][i] / 255f * 1.6f);
            for (int c = 0; c < 3; c++) {
                float pre = ac[c][i];
                pre = pre * (1 - ga) + glow[c][i] * ga;
                pre = pre * (1 - la) + nc[c][i];
                ac[c][i] = pre;
            }
            float a = ac[3][i] / 255f;
            ac[3][i] = (a + (1 - a) * Math.Max(la, ga)) * 255f;
        }
        Bitmap res = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        int[] px = new int[w * h];
        for (int i = 0; i < px.Length; i++) {
            float a = ac[3][i];
            if (a <= 0.5f) continue;
            int A = (int)Math.Min(255, Math.Round(a));
            float k = 255f / a;
            int r = (int)Math.Max(0, Math.Min(255, Math.Round(ac[0][i] * k)));
            int gg = (int)Math.Max(0, Math.Min(255, Math.Round(ac[1][i] * k)));
            int b = (int)Math.Max(0, Math.Min(255, Math.Round(ac[2][i] * k)));
            px[i] = (A << 24) | (r << 16) | (gg << 8) | b;
        }
        BitmapData od = res.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(px, 0, od.Scan0, px.Length);
        res.UnlockBits(od);
        art.Dispose(); neon.Dispose();
        return res;
    }

    // Premultiplied colour planes and alpha, 0..255.
    static float[][] Planes(Bitmap b) {
        int w = b.Width, h = b.Height;
        int[] raw = new int[w * h];
        BitmapData d = b.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        System.Runtime.InteropServices.Marshal.Copy(d.Scan0, raw, 0, raw.Length);
        b.UnlockBits(d);
        float[][] p = { new float[w * h], new float[w * h], new float[w * h], new float[w * h] };
        for (int i = 0; i < raw.Length; i++) {
            float a = (raw[i] >> 24) & 255;
            p[0][i] = ((raw[i] >> 16) & 255) * a / 255f; p[1][i] = ((raw[i] >> 8) & 255) * a / 255f; p[2][i] = (raw[i] & 255) * a / 255f; p[3][i] = a;
        }
        return p;
    }
}
