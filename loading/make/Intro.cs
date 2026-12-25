using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Threading.Tasks;

// The launcher's opening, frame by frame. The disc is water that hums: a standing wave of sixfold symmetry. Under it
// lies the 6: rings of its own shape run out from it and in, it rises through them, bent by the water as anything
// under water is, and stands when it is out. It is struck seven times; each blow runs along its line as a wave and
// through the water as one ripple. On the seventh the 6 flows open into the snake, which spins after its own tail,
// takes it in three gulps while the spin dies away, and lies still as the logo. The water is one wave worked out over
// the disc, pushed by the line where the line is; each frame is the mean of eight moments, as a camera sees it.
public static class ViceIntro {
    const int S = 2;                                       // the logo's working scale (as Make(source, 2))
    static float Clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
    static float Smooth(float a, float b, float x) { float t = Clamp((x - a) / (b - a)); return t * t * (3 - 2 * t); }
    static float Smoother(float t) { t = Clamp(t); return t * t * t * (t * (t * 6 - 15) + 10); }
    static float Lerp(float a, float b, float t) { return a + (b - a) * t; }

    // The Bessel function J_n, by its integral.
    static double Bessel(int n, double x) {
        double sum = 0; const int m = 160;
        for (int i = 0; i <= m; i++) {
            double a = Math.PI * i / m, v = Math.Cos(n * a - x * Math.Sin(a));
            sum += (i == 0 || i == m) ? v / 2 : v;
        }
        return sum / m;
    }

    static float Sample(float[] p, int w, int h, double x, double y) {
        if (x < 0 || y < 0 || x >= w - 1 || y >= h - 1) return 0;
        int ix = (int)x, iy = (int)y; float fx = (float)(x - ix), fy = (float)(y - iy);
        int i = iy * w + ix;
        return (p[i] * (1 - fx) + p[i + 1] * fx) * (1 - fy) + (p[i + w] * (1 - fx) + p[i + w + 1] * fx) * fy;
    }

    // Half the line's width at s, thinner toward both ends.
    static float Half(float s) { return 17f * (0.22f + 0.78f * Smooth(0f, 0.16f, s) * Smooth(0f, 0.20f, 1 - s)); }

    // The rotation that lays shape p best on shape q (both about their middles).
    static double Turn(double[] px, double[] py, double[] qx, double[] qy) {
        double c = 0, s = 0;
        for (int a = 0; a < px.Length; a++) { c += px[a] * qx[a] + py[a] * qy[a]; s += px[a] * qy[a] - py[a] * qx[a]; }
        return Math.Atan2(s, c);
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
        double th0 = -80 * Math.PI / 180, span = 320 * Math.PI / 180;   // the body: from the tail in the mouth clockwise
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
                // The end of the tail, past the fang: the body's, though it lies in the mouth.
                bool tailEnd = deg >= -80 && deg <= -35 && x > 345 * S && y > 151 * S && y < 216 * S && rr >= 132 * S && rr <= 236 * S;
                if ((headSector || headInside) && !tailEnd) headSrc[i] = ink[i]; else if (rr >= 150 * S || tailEnd) snakeSrc[i] = ink[i];
            }

        // The strip: n_s along the body, n_v across (radii 132..236).
        int ns = 5000, nv = 460;
        float rho0 = 132 * S, rho1 = 236 * S;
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
                if (strip[a * nv + b] > 0.08f) vReach = Math.Max(vReach, rho0 + (rho1 - rho0) * b / (nv - 1) - rm);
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
        // ---- the motion, worked out before any frame is drawn
        // Seven blows, evenly spaced, each harder than the one before; the 6 opens on the seventh.
        const int BLOWS = 7, N = 601, SUB = 8, STEPS = 8;
        const double RISE = 0.95, STANDS = 2.55, FIRST = 3.00, EVERY = 0.42;   // the 6 starts to rise; it stands; the first blow; from blow to blow
        const double SPIN = 2.75;                                              // from the seventh blow until the snake lies still
        double[] hard = { 11.0, 12.0, 13.0, 14.2, 15.6, 17.2, 19.0 };          // how far the line swings (of the drawing's 620)
        double[] part = { 0.74, 0.14, 0.12 }, gulp = { 1.20, 1.78, 2.26 };                                  // when it swallows, after the seventh blow
        double C = FIRST + EVERY * (BLOWS - 1);
        int samples = frames * SUB;
        double dtS = 1.0 / (fps * SUB), dt = dtS / STEPS, dsN = 1.0 / (N - 1);
        float[][] mx = new float[samples][], my = new float[samples][], mh = new float[samples][], mq = new float[samples][], mo = new float[samples][], md = new float[samples][];
        float[] mSigma = new float[samples], mHead = new float[samples], mEaten = new float[samples], mJaw = new float[samples];
        {
            double[] kSix = new double[N];
            for (int a = 0; a < N; a++) kSix[a] = k6s[a * (ns - 1) / (N - 1)];
            // The line's swing across itself: a wave on a string with free ends, struck at the tip. The size of one
            // blow's wave is measured first, so `hard` is what the eye sees.
            double[] shape = new double[N];
            for (int a = 0; a < N; a++) { double u = (a * dsN - 0.95) / 0.045; shape[a] = Math.Exp(-u * u); }
            const double speed = 1 / 0.30, fade = 4.2;
            Func<double, double> blow = t => { double u = (t - 0.05) / 0.026; return -u * Math.Exp(-u * u); };
            Action<double[], double[], double> swing = (y, v, push) => {
                double cc = speed * speed / (dsN * dsN);
                for (int a = 0; a < N; a++) {
                    double l = y[a == 0 ? 1 : a - 1], r = y[a == N - 1 ? N - 2 : a + 1];
                    v[a] += dt * (cc * (l + r - 2 * y[a]) - 2 * fade * v[a] + push * shape[a]);
                }
                for (int a = 0; a < N; a++) y[a] += dt * v[a];
            };
            double unit = 0;
            { double[] y = new double[N], v = new double[N]; for (double t = 0; t < 0.32; t += dt) { swing(y, v, blow(t)); for (int a = N / 5; a < 4 * N / 5; a++) unit = Math.Max(unit, Math.Abs(y[a])); } }

            double[] yy = new double[N], yv = new double[N], kap = new double[N];
            double[] sx = new double[N], sy = new double[N], sh = new double[N], wx = new double[N], wy = new double[N];
            double phi = 325 * Math.PI / 180;
            double sixX = cx - 6 * S, sixY = cy + 34 * S;
            double[][] lx = new double[samples][], ly = new double[samples][], lh = new double[samples][];
            double[] free = new double[samples];
            for (int j = 0; j < samples; j++) {
                for (int st = 0; st < STEPS; st++) {
                    double t = j * dtS + st * dt, push = 0;
                    for (int b = 0; b < BLOWS; b++) push += hard[b] * S / unit * blow(t - (FIRST + EVERY * b));
                    swing(yy, yv, push);
                }
                double x = j * dtS - C, eaten = 0;
                // The 6 flows open from its tip to its tail, a little wider than the ring; the first bite takes the tail, the others take it in.
                for (int g = 0; g < gulp.Length; g++) eaten += part[g] * Smoother((float)((x - gulp[g]) / (g == 0 ? 0.50 : 0.36)));
                double wide6 = 0.19 * Smoother((float)((x - 0.10) / 0.80)) * (1 - eaten), kEnd = kRing * (1 - wide6), theta = 0;
                for (int a = 0; a < N; a++) kap[a] = kSix[a] + (kEnd - kSix[a]) * Smoother((float)((x - 0.02 - 0.22 * (1 - a * dsN)) / 0.90));
                double size = 0.735 + 0.265 * Smoother((float)((x - 0.10) / 1.60));
                sh[N - 1] = 0; for (int a = N - 2; a >= 0; a--) { double d1 = dsN * (kap[a] + kap[a + 1]) / 2; sh[a] = sh[a + 1] - d1; theta += d1; }
                sx[0] = 0; sy[0] = 0; double gx = 0, gy = 0;
                for (int a = 1; a < N; a++) {
                    double hm = (sh[a - 1] + sh[a]) / 2;
                    sx[a] = sx[a - 1] + size * L * dsN * Math.Cos(hm); sy[a] = sy[a - 1] + size * L * dsN * Math.Sin(hm);
                    gx += sx[a]; gy += sy[a];
                }
                gx /= N; gy /= N;
                for (int a = 0; a < N; a++) { sx[a] -= gx; sy[a] -= gy; }
                // Changing shape turns it no more than a free body turns; the spin comes on top.
                if (j > 0) phi = Turn(sx, sy, wx, wy);
                double pc = Math.Cos(phi), ps = Math.Sin(phi);
                for (int a = 0; a < N; a++) { wx[a] = pc * sx[a] - ps * sy[a]; wy[a] = ps * sx[a] + pc * sy[a]; }
                free[j] = phi;
                // What it spins about: the 6's middle, then the ring's centre.
                double about = Smoother((float)(x / 0.95)), radius = size * L / theta, reachIn = about * radius * Math.Sin(theta / 2) / (theta / 2), at = sh[N / 2] - Math.PI / 2;
                lx[j] = new double[N]; ly[j] = new double[N]; lh[j] = (double[])sh.Clone();
                for (int a = 0; a < N; a++) { lx[j][a] = sx[a] + reachIn * Math.Cos(at); ly[j][a] = sy[a] + reachIn * Math.Sin(at); }
                mq[j] = new float[N]; mo[j] = new float[N]; md[j] = new float[N];
                for (int a = 0; a < N; a++) {
                    double s = a * dsN, full = 0.5 + 0.5 * Smoother((float)((x - 0.05 - 0.22 * (1 - s)) / 0.90));
                    // What it swallowed runs down the neck.
                    foreach (double g in gulp) { double go = (x - g - 0.16) / 0.70; if (go > 0 && go < 1) { double u = (s - (0.97 - 0.42 * go)) / 0.035; full += 0.13 * Math.Sin(Math.PI * go) * Math.Exp(-u * u); } }
                    mq[j][a] = (float)full;
                    mo[j][a] = (float)(yy[a] * (1 - Smoother((float)((x - 0.2) / 0.9))));
                    md[j][a] = Smoother((float)((x - 0.12 - 0.30 * (1 - s)) / 0.85));     // from the plain line to the scales
                }
                mSigma[j] = (float)size; mHead[j] = Smoother((float)((x - 0.12) / 0.80)); mEaten[j] = (float)eaten;
                // The jaws: nearly shut as it swims, wide before each gulp, down on the tail with it; at rest as drawn.
                double shutJaw = 24 * (1 - Smooth(0.90f, 1.22f, (float)x));
                foreach (double g in gulp) shutJaw += (g == gulp[2] ? 9 : 15) * Smooth((float)g + 0.02f, (float)g + 0.16f, (float)x) * (1 - Smooth((float)g + 0.20f, (float)g + 0.42f, (float)x));
                mJaw[j] = (float)(shutJaw * Math.PI / 180);
            }
            // The spin: off with the seventh blow, fast at once and long in dying away; how many turns is what brings the
            // head to its place in the logo.
            double[] turned = new double[samples]; double whole = 0;
            for (int j = 0; j < samples; j++) { double u = (j * dtS - C) / SPIN; if (u > 0 && u < 1) whole += u * Math.Pow(1 - u, 2.1); turned[j] = whole; }
            double want = endHeadingRing - free[samples - 1]; while (want < 1.75 * 2 * Math.PI) want += 2 * Math.PI; while (want >= 2.75 * 2 * Math.PI) want -= 2 * Math.PI;
            for (int j = 0; j < samples; j++) {
                double x = j * dtS - C, a0 = free[j] + want * turned[j] / whole, pc = Math.Cos(a0), ps = Math.Sin(a0), go = Smoother((float)(x / 0.95));
                double px = sixX + (cx - sixX) * go, py = sixY + (cy - sixY) * go;
                mx[j] = new float[N]; my[j] = new float[N]; mh[j] = new float[N];
                for (int a = 0; a < N; a++) {
                    mx[j][a] = (float)(px + pc * lx[j][a] - ps * ly[j][a]); my[j][a] = (float)(py + ps * lx[j][a] + pc * ly[j][a]); mh[j][a] = (float)(lh[j][a] + a0);
                }
            }
            // Kept inside the disc: how far each moment must shrink, the need spread over the moments round it so that no
            // edge shows in time.
            double[] need = new double[samples], soft = new double[samples];
            for (int j = 0; j < samples; j++) {
                double far = 0, size = mSigma[j];
                for (int a = 0; a < N; a += 3) { double dx = mx[j][a] - cx, dy = my[j][a] - cy; far = Math.Max(far, Math.Sqrt(dx * dx + dy * dy) + size * vReach * mq[j][a]); }
                double hd = mh[j][N - 1] - endHeadingRing, hc = Math.Cos(hd), hsn = Math.Sin(hd), k = size * Math.Max(0f, mHead[j]);
                foreach (double[] pt in headPts) { double X = mx[j][N - 1] + k * (hc * pt[0] - hsn * pt[1]) - cx, Y = my[j][N - 1] + k * (hsn * pt[0] + hc * pt[1]) - cy; far = Math.Max(far, Math.Sqrt(X * X + Y * Y)); }
                need[j] = Math.Min(1, limit / far);
            }
            int wide = (int)(0.10 / dtS);
            double[] low = new double[samples];
            for (int j = 0; j < samples; j++) { low[j] = 1; for (int b = Math.Max(0, j - wide); b <= Math.Min(samples - 1, j + wide); b++) low[j] = Math.Min(low[j], need[b]); }
            for (int j = 0; j < samples; j++) {
                double sum = 0, n = 0;
                for (int b = -wide; b <= wide; b++) { double g = 1 + Math.Cos(Math.PI * b / (wide + 1)); sum += g * low[Math.Max(0, Math.Min(samples - 1, j + b))]; n += g; }
                soft[j] = sum / n;
            }
            for (int j = 0; j < samples; j++) {
                double k = soft[j]; if (k > 0.99999) continue;
                for (int a = 0; a < N; a++) { mx[j][a] = (float)(cx + (mx[j][a] - cx) * k); my[j][a] = (float)(cy + (my[j][a] - cy) * k); }
                mSigma[j] *= (float)k;
            }
        }

        // ---- the water: one wave over the disc, pushed where the line is: by the 6's hum while it rises, by each blow,
        // and by the snake as it spins. One cell a unit of the drawing.
        const int G = 640; const double pace = 150, longWave = 40; double beat = 2 * Math.PI * pace / longWave;
        float[][] water = new float[frames][];
        float[] calm = new float[G * G], from6 = new float[G * G], beside = new float[G * G];
        Parallel.For(0, G, y => {
            for (int x = 0; x < G; x++) {
                double X = (x - G / 2 + 0.5) * S + cx, Y = (y - G / 2 + 0.5) * S + cy, best = 1e18;
                double past = Math.Max(0, Math.Sqrt((X - cx) * (X - cx) + (Y - cy) * (Y - cy)) / S - 228) / 90; calm[y * G + x] = (float)(1.1 + past * past * 16);
                for (int a = 0; a < N; a++) { double dx = X - mx[0][a], dy = Y - my[0][a]; best = Math.Min(best, dx * dx + dy * dy); }
                from6[y * G + x] = (float)(Math.Sqrt(best) / S); beside[y * G + x] = (float)Math.Exp(-best / (S * S * 190.0));
            }
        });
        {
            int inner = 6; double step = 1 / (fps * inner), k = pace * pace * step * step;
            float[] now = new float[G * G], before = new float[G * G], push6 = new float[G * G];
            for (int i = 0; i < G * G; i++) push6[i] = (float)Math.Exp(-from6[i] * from6[i] / 81);
            for (int f = 0; f < frames; f++) {
                water[f] = (float[])now.Clone();
                float[] push = push6; double drive = 0; int j = Math.Min(samples - 1, f * SUB);
                if (f / fps > C) {
                    // Where the line is now, and how fast it goes.
                    push = new float[G * G]; int was = j - SUB; double fast = 0;
                    for (int a = 0; a < N; a += 2) {
                        double X = (mx[j][a] - cx) / S + G / 2 - 0.5, Y = (my[j][a] - cy) / S + G / 2 - 0.5;
                        fast = Math.Max(fast, Math.Sqrt((mx[j][a] - mx[was][a]) * (mx[j][a] - mx[was][a]) + (my[j][a] - my[was][a]) * (my[j][a] - my[was][a])) / S * fps);
                        for (int y = Math.Max(0, (int)Y - 18); y <= Math.Min(G - 1, (int)Y + 18); y++)
                            for (int x = Math.Max(0, (int)X - 18); x <= Math.Min(G - 1, (int)X + 18); x++) { float g = (float)Math.Exp(-((x - X) * (x - X) + (y - Y) * (y - Y)) / 81); if (g > push[y * G + x]) push[y * G + x] = g; }
                    }
                    drive = 48 * Math.Min(1, fast / 900);
                }
                for (int q = 0; q < inner; q++) {
                    double T = f / fps + q * step, much = 0;
                    if (T < C) much = 340 * Smooth(0.55f, 1.60f, (float)T) * (1 - Smooth((float)STANDS - 0.75f, (float)STANDS + 0.05f, (float)T)) * Math.Sin(beat * T); else much = drive * Math.Sin(beat * T);
                    for (int b = 0; b < BLOWS; b++) { double u = (T - (FIRST + EVERY * b) - 0.09) / 0.06; if (u * u < 16) much += -620 * (0.55 + 0.45 * hard[b] / 19.0) * u * Math.Exp(-u * u); }
                    float[] n0 = now, b0 = before, next = new float[G * G]; float F = (float)(much * step * step);
                    Parallel.For(1, G - 1, y => {
                        for (int x = 1; x < G - 1; x++) {
                            int i = y * G + x; float c = n0[i];
                            next[i] = c + (c - b0[i]) * (1 - calm[i] * (float)step) + (float)k * (n0[i - 1] + n0[i + 1] + n0[i - G] + n0[i + G] - 4 * c) + F * push[i];
                        }
                    });
                    before = now; now = next;
                }
            }
        }
        // The hum it starts from: a standing wave of sixfold symmetry over the disc, as long as the 6's own.
        float[] hum = new float[G * G], hum2 = new float[G * G];         // (two patterns a quarter beat apart: it never goes blank)
        {
            double kk = 2 * Math.PI * 226 / longWave; int tn = 2048; double[] j0 = new double[tn], j6 = new double[tn], j12 = new double[tn];
            for (int a = 0; a < tn; a++) { double x = kk * a / (tn - 1); j0[a] = Bessel(0, x); j6[a] = Bessel(6, x); j12[a] = Bessel(12, x); }
            float most = 0;
            for (int y = 0; y < G; y++)
                for (int x = 0; x < G; x++) {
                    double dx = x - G / 2 + 0.5, dy = y - G / 2 + 0.5, rr = Math.Sqrt(dx * dx + dy * dy) / 226; if (rr >= 1) continue;
                    int a = (int)(rr * (tn - 1)); double th = Math.Atan2(dy, dx) + Math.PI / 2;
                    hum[y * G + x] = (float)(0.45 * j0[a] + 1.5 * j6[a] * Math.Cos(6 * th)); hum2[y * G + x] = (float)(0.30 * j0[a] - 0.5 * j6[a] * Math.Cos(6 * th) + 1.5 * j12[a] * Math.Cos(12 * th));
                    if (rr > 0.12) most = Math.Max(most, Math.Abs(hum[y * G + x]));
                }
            for (int i = 0; i < G * G; i++) { hum[i] = Math.Max(-1.2f, Math.Min(1.2f, hum[i] / most)); hum2[i] = Math.Max(-1.2f, Math.Min(1.2f, hum2[i] / most)); }
        }
        // The water's height in frame f: the hum, the waves, and the swell the 6 lifts as it comes up.
        Func<int, float[]> height = f => {
            float T = f / fps; float[] sea = new float[G * G], w0 = water[f];
            float up6 = Smoother((T - (float)RISE) / (float)(STANDS - RISE));
            float low = Smooth(0.02f, 0.55f, T) * (1 - Smooth(0.85f, 1.90f, T)) * 0.75f, low2 = low * (float)Math.Sin(0.55 * beat * T); low *= (float)Math.Cos(0.55 * beat * T);
            float lift = 0.62f * Smooth((float)RISE - 0.45f, (float)RISE + 0.75f, T) * (1 - 0.75f * up6) * (1 - Smooth((float)C, (float)C + 0.35f, T));
            float hold = 0.9f * Smooth(0.55f, (float)RISE + 0.2f, T) * (1 - Smooth((float)STANDS, (float)STANDS + 0.4f, T));   // the 6 itself bears the water up
            float still = (1 - 0.5f * Smooth((float)C + 0.3f, (float)C + 1.0f, T)) * (1 - Smooth((float)(C + SPIN) - 0.3f, (float)(C + SPIN) + 0.5f, T));
            for (int i = 0; i < G * G; i++) sea[i] = (low * hum[i] + low2 * hum2[i] + w0[i] * (1 - hold * beside[i])) * still + (lift > 0 ? lift * (float)Math.Exp(-from6[i] * from6[i] / 130) : 0);
            return sea;
        };

        Parallel.For(0, frames, f => {
        float[] accV = new float[n2], accW = new float[n2], tailV = new float[n2], tailW = new float[n2];
        float[] one = new float[n2], snake = new float[n2], lineA = new float[n2], sunA = new float[n2], figA = new float[n2];
        float[] oR = new float[n2], oG = new float[n2], oB = new float[n2];
        {
            float T = f / fps, c0 = (float)C;
            float e = Smooth(c0 + 1.10f, c0 + 2.90f, T);        // from the 6's light to the snake's
            float[] sea = height(f);
            float up6 = Smoother((T - (float)RISE) / (float)(STANDS - RISE)), seen = Smooth(0.01f, 0.55f, up6), broad = 0.62f + 0.38f * up6;
            float sunVis = Smooth(c0 + 2.25f, c0 + 2.95f, T);
            float sunGo = Smoother((T - c0 - 2.85f) / 1.10f);
            float figVis = Smooth(c0 + 3.40f, c0 + 3.95f, T);
            float toLogo = Smooth(c0 + 3.95f, c0 + 4.25f, T);

            // The line at eight moments of the frame, averaged.
            for (int m = 0; m < SUB; m++) {
                int j = f * SUB + m;
                float[] X0 = mx[j], Y0 = my[j], H0 = mh[j], Q0 = mq[j], O0 = mo[j], D0 = md[j];
                float sigma = mSigma[j], eaten = mEaten[j];
                Array.Clear(accV, 0, n2); Array.Clear(accW, 0, n2); Array.Clear(tailV, 0, n2); Array.Clear(tailW, 0, n2);
                for (int a = 0; a < ns; a++) {
                    float s = (float)a / (ns - 1), u = s * (N - 1); int n = Math.Max(0, Math.Min(N - 2, (int)u)); float z = u - n;
                    float swell = Lerp(Q0[n], Q0[n + 1], z), off = Lerp(O0[n], O0[n + 1], z), scaled = Lerp(D0[n], D0[n + 1], z);
                    double head = Lerp(H0[n], H0[n + 1], z), slope = (O0[n + 1] - O0[n]) * (N - 1) / (sigma * L);
                    double ax = Lerp(X0[n], X0[n + 1], z) + off * Math.Sin(head), ay = Lerp(Y0[n], Y0[n + 1], z) - off * Math.Cos(head);
                    head -= Math.Atan(slope);
                    double nx = Math.Sin(head), ny = -Math.Cos(head);
                    // The tail runs out to a point until it is swallowed; the line fills to the body's breadth as the scales come.
                    float held = Clamp((eaten - 0.70f) / 0.30f), point = Lerp(Smooth(0f, 0.24f, s), 1f, held);
                    // Its scales go with it; the drawing's own end of the tail, which lies in the mouth, comes last.
                    int least = (int)(190 * (1 - held)), scale = a - (int)(0.09f * ns * (1 - held) * (1 - s) * (1 - s) * (1 - s));
                    if (scale < least) scale = 2 * least - scale;
                    swell *= Lerp(1f, 0.06f + 0.94f * point, scaled);
                    float half = Lerp(Half(s) * 2 * broad, 38f, scaled) * S * swell;
                    float[] V = s < 0.12f ? tailV : accV, W = s < 0.12f ? tailW : accW;
                    for (int b = 0; b < nv; b++) {
                        double v = (rho0 + (rho1 - rho0) * b / (nv - 1) - rm) * swell;
                        float g = scaled < 1 ? Clamp((float)((half - Math.Abs(v)) / (2.6 * S))) : 0;
                        if (scaled > 0) g = Lerp(g, strip[scale * nv + b], scaled);
                        double X = ax + sigma * v * nx - ox, Y = ay + sigma * v * ny - oy;
                        if (X < 0 || Y < 0 || X >= side - 1 || Y >= side - 1) continue;
                        int ix = (int)X, iy = (int)Y; float fx = (float)(X - ix), fy = (float)(Y - iy);
                        int i = iy * side + ix;
                        float w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
                        V[i] += g * w00; W[i] += w00; V[i + 1] += g * w10; W[i + 1] += w10;
                        V[i + side] += g * w01; W[i + side] += w01; V[i + side + 1] += g * w11; W[i + side + 1] += w11;
                    }
                }
                for (int i = 0; i < n2; i++)
                    one[i] = Math.Max(accW[i] > 1e-4f ? accV[i] / accW[i] : 0, tailW[i] > 1e-4f ? tailV[i] / tailW[i] : 0);
                // The head comes out of the line's tip.
                float size = mHead[j], there = Clamp(size * 3f);
                if (there > 0 && size > 0.02f) {
                    double tipH = mh[j][N - 1] - Math.Atan((O0[N - 1] - O0[N - 2]) * (N - 1) / (sigma * L));
                    double dh = tipH - endHeadingRing, cosd = Math.Cos(dh), sind = Math.Sin(dh), k = sigma * size;
                    double hx = X0[N - 1] + O0[N - 1] * Math.Sin(mh[j][N - 1]), hy = Y0[N - 1] - O0[N - 1] * Math.Cos(mh[j][N - 1]);
                    int reach = (int)(270 * S * k) + 2; float jaw = mJaw[j]; double jx = 293 * S, jy = 173 * S;
                    int y0 = Math.Max(0, (int)hy - oy - reach), y1 = Math.Min(side, (int)hy - oy + reach), x0 = Math.Max(0, (int)hx - ox - reach), x1 = Math.Min(side, (int)hx - ox + reach);
                    for (int y = y0; y < y1; y++)
                        for (int x = x0; x < x1; x++) {
                            double qx = x + ox - hx, qy = y + oy - hy;
                            double sx = pEndX + (cosd * qx + sind * qy) / k, sy = pEndY + (-sind * qx + cosd * qy) / k;
                            if (jaw != 0) {
                                // The jaws turn about the corner of the mouth, one up, one down; what lies between is drawn together.
                                double ex = sx - jx, ey = sy - jy, far = Math.Sqrt(ex * ex + ey * ey), way = Math.Atan2(ey, ex), wide = Math.Abs(way);
                                double by1 = jaw * Math.Max(-1, Math.Min(1, way / 0.42)) * Smooth(3f * S, 26f * S, (float)far) * (1 - Smooth(1.65f, 2.55f, (float)wide));
                                sx = jx + far * Math.Cos(way + by1); sy = jy + far * Math.Sin(way + by1);
                            }
                            if (sx < 200 * S || sx > 420 * S || sy < 90 * S || sy > 330 * S) continue;
                            float g = Sample(headSrc, w, h, sx, sy) * there;
                            int i = y * side + x;
                            if (g > one[i]) one[i] = g;
                        }
                }
                for (int i = 0; i < n2; i++) snake[i] += one[i] / SUB;
            }
            // Under water it is seen through the waves: bent by their slope, the less the higher it comes.
            if (up6 < 1) {
                float bend = 95f * S * (1 - up6); float[] dry = (float[])snake.Clone();
                for (int y = 0; y < side; y++)
                    for (int x = 0; x < side; x++) {
                        double gx = (x + ox - cx) / (double)S + G / 2 - 0.5, gy = (y + oy - cy) / (double)S + G / 2 - 0.5;
                        float ax = (Sample(sea, G, G, gx + 1.5, gy) - Sample(sea, G, G, gx - 1.5, gy)) / 3, ay = (Sample(sea, G, G, gx, gy + 1.5) - Sample(sea, G, G, gx, gy - 1.5)) / 3;
                        snake[y * side + x] = seen * Sample(dry, side, side, x + bend * ax, y + bend * ay);
                    }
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

            // Layers, as the logo has them: the disc and its ripples, the sun, Sisyphus' lines, the line's glow, the
            // ghost, the pink halo.
            float kA = Lerp(0.62f, 0.20f, e), kM = Lerp(0.30f, 0.12f, e), flash = 0;
            for (int b = 0; b < BLOWS; b++) {
                float since = T - (float)(FIRST + EVERY * b) - 0.05f;
                if (since > 0) flash = Math.Max(flash, (float)(0.55 + 0.45 * hard[b] / 21.0) * (float)Math.Exp(-since * 7));
            }
            float[] mist = ViceRecolor.Blur(snake, side, side, 3 * S);
            float glowK = 0.45f * (1 - e) * (1 + 0.9f * flash);
            float[] glow = glowK > 0 ? ViceRecolor.Blur(snake, side, side, 7 * S) : null;
            for (int i = 0; i < n2; i++) figA[i] = Math.Max(sunA[i], lineA[i]);
            bool anyFig = sunVis > 0 || figVis > 0;
            float[] halo = anyFig ? ViceRecolor.Blur(figA, side, side, 4 * S) : null;
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++) {
                    int i = y * side + x;
                    float r = bgR[i], g = bgG[i], b = bgB[i];
                    {
                        // The water as light gathers in it: thin bright lines on the crests, white where they are
                        // high, a breath of pink in the hollows.
                        float up = Sample(sea, G, G, (x + ox - cx) / (double)S + G / 2 - 0.5, (y + oy - cy) / (double)S + G / 2 - 0.5);
                        if (up > 0) {
                            float u = Math.Min(1.4f, up * 2.1f), near = Math.Min(0.62f, u * u * 0.75f), crest = 0.55f * Smooth(0.75f, 1.4f, u);
                            r += (line[0] - r) * near; g += (line[1] - g) * near; b += (line[2] - b) * near;
                            r += (ghost[0] - r) * crest; g += (ghost[1] - g) * crest; b += (ghost[2] - b) * crest;
                        } else {
                            float far = Math.Min(0.40f, -up * 1.1f);
                            r += (pink[0] - r) * far; g += (pink[1] - g) * far; b += (pink[2] - b) * far;
                        }
                    }
                    if (sunA[i] > 0) {
                        float t = Clamp(((y + oy) - (sY - sR)) / (2f * sR));
                        float[] sc = ViceRecolor.Ramp(t, new float[] { 0f, 0.5f, 1f }, new int[] { 0xE3B23F, 0xDD6A3A, 0xCC2A80 });
                        r += (sc[0] - r) * sunA[i]; g += (sc[1] - g) * sunA[i]; b += (sc[2] - b) * sunA[i];
                    }
                    if (lineA[i] > 0) { r += (line[0] - r) * lineA[i]; g += (line[1] - g) * lineA[i]; b += (line[2] - b) * lineA[i]; }
                    if (glow != null) {
                        float ga = Math.Min(1f, Math.Min(1f, glow[i] * 2.0f) * glowK);
                        r += (pink[0] - r) * ga; g += (pink[1] - g) * ga; b += (pink[2] - b) * ga;
                    }
                    float sa = Math.Min(1f, snake[i] * kA + mist[i] * kM);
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
            using (EncoderParameters ep = new EncoderParameters(1))
            using (Bitmap full = new Bitmap(side, side, PixelFormat.Format32bppArgb)) {
                ep.Param[0] = new EncoderParameter(System.Drawing.Imaging.Encoder.Quality, quality);
                BitmapData od = full.LockBits(new Rectangle(0, 0, side, side), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                System.Runtime.InteropServices.Marshal.Copy(outPx, 0, od.Scan0, n2);
                full.UnlockBits(od);
                using (Bitmap small = ViceRecolor.Resize(full, frameSide))
                    small.Save(Path.Combine(outDir, f.ToString("000") + ".jpg"), jpg, ep);
            }
        }
        });
        return string.Format("{0} frames, {1}x{1}", frames, frameSide);
    }
}
