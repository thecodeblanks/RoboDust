using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using Microsoft.Win32;

namespace RoboDust;

/// A premultiplied BGRA picture, top row first: the format the native side takes.
internal sealed class Pixels
{
    public int W, H;
    public uint[] Px = Array.Empty<uint>();

    public static Pixels From(Bitmap b)
    {
        var p = new Pixels { W = b.Width, H = b.Height, Px = new uint[b.Width * b.Height] };
        var d = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppPArgb);
        for (int y = 0; y < b.Height; y++)
        {
            int[] row = new int[b.Width];
            Marshal.Copy(d.Scan0 + y * d.Stride, row, 0, b.Width);
            Buffer.BlockCopy(row, 0, p.Px, y * b.Width * 4, b.Width * 4);
        }
        b.UnlockBits(d);
        return p;
    }

    public static Bitmap ToBitmap(uint[] px, int w, int h)
    {
        var b = new Bitmap(w, h, PixelFormat.Format32bppPArgb);
        var d = b.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppPArgb);
        int[] row = new int[w];
        for (int y = 0; y < h; y++)
        {
            Buffer.BlockCopy(px, y * w * 4, row, 0, w * 4);
            Marshal.Copy(row, 0, d.Scan0 + y * d.Stride, w);
        }
        b.UnlockBits(d);
        return b;
    }
}

/// Turns entries into an icon and a label picture each, drawn to match Explorer's desktop.
/// A port of SpriteFactory in Items.swift.
internal static class Sprites
{
    public const float IconPts = 64;
    public static readonly SizeF LabelPts = new(124, 34);

    public static Graphics Hq(Bitmap b)
    {
        var g = Graphics.FromImage(b);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        g.CompositingQuality = CompositingQuality.HighQuality;
        return g;
    }

    struct Rng
    {
        ulong s;
        public Rng(ulong seed) { s = unchecked(seed * 0x9E3779B97F4A7C15UL) | 1; }
        public float R(float a, float b) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return a + (b - a) * ((s >> 40) / (float)(1UL << 24)); }
    }

    public static Bitmap SampleThumbnail(int seed, bool tall)
    {
        var rng = new Rng((ulong)(seed + 91));
        int w = 256, h = tall ? 170 : 200;
        var b = new Bitmap(w, h, PixelFormat.Format32bppPArgb);
        using var g = Hq(b);
        Color C(float a = 1) => Color.FromArgb((int)(a * 255), (int)(rng.R(0.15f, 0.95f) * 255), (int)(rng.R(0.2f, 0.9f) * 255), (int)(rng.R(0.2f, 0.95f) * 255));
        using (var grad = new LinearGradientBrush(new Point(0, 0), new Point(w, h), Color.Black, Color.Black))
        {
            grad.InterpolationColors = new ColorBlend { Colors = new[] { C(), C(), C() }, Positions = new[] { 0f, 0.55f, 1f } };
            g.FillRectangle(grad, 0, 0, w, h);
        }
        if (tall)
        {
            using var paper = new SolidBrush(Color.FromArgb(250, 250, 250));
            using var bar = new SolidBrush(Color.FromArgb(209, 209, 209));
            using var line = new SolidBrush(Color.FromArgb(184, 184, 184));
            g.FillRectangle(paper, 18, 18, w - 36, h - 36);
            g.FillRectangle(bar, 18, 18, w - 36, 24);
            for (int i = 0; i < 5; i++) g.FillRectangle(line, 34, 58 + i * 18, rng.R(80, 170), 8);
        }
        else
        {
            for (int i = 0; i < 6; i++)
            {
                using var br = new SolidBrush(C(0.5f));
                float d = rng.R(40, 120);
                g.FillEllipse(br, rng.R(-20, 220), rng.R(-20, 170), d, d);
            }
        }
        return b;
    }

    static RectangleF Fit(SizeF s, RectangleF box)
    {
        float k = Math.Min(box.Width / s.Width, box.Height / s.Height);
        float w = s.Width * k, h = s.Height * k;
        return new RectangleF(MathF.Round(box.X + (box.Width - w) / 2), MathF.Round(box.Y + (box.Height - h) / 2), MathF.Round(w), MathF.Round(h));
    }

    /// texPx is the sprite's side in pixels (64 points); iconPx the desktop's real icon size.
    public static Bitmap Icon(DeskEntry e, int texPx, int iconPx)
    {
        var b = new Bitmap(texPx, texPx, PixelFormat.Format32bppPArgb);
        using var g = Hq(b);
        float o = (texPx - iconPx) / 2f;
        var box = new RectangleF(o, o, iconPx, iconPx);
        if (e.SampleImage is { } img)
        {
            // Sample pictures get a white preview border with a soft shadow.
            var f = Fit(img.Size, RectangleF.Inflate(box, -iconPx * 0.08f, -iconPx * 0.08f));
            for (int i = 3; i >= 1; i--)
            {
                using var sh = new SolidBrush(Color.FromArgb(28, 0, 0, 0));
                g.FillRectangle(sh, RectangleF.Inflate(new RectangleF(f.X, f.Y + 2, f.Width, f.Height), i + 2, i + 2));
            }
            g.FillRectangle(Brushes.White, RectangleF.Inflate(f, 3, 3));
            g.DrawImage(img, f);
            return b;
        }
        uint[] px = new uint[iconPx * iconPx * 4];
        Bitmap? pic = null;
        if (e.Path != null)
        {
            int cap = px.Length;
            if (Native.rd_shell_image(e.Path, iconPx, 0, px, cap, out int w, out int h) != 0) pic = Pixels.ToBitmap(px, w, h);
        }
        else if (Native.rd_type_icon(e.IsFolder ? "folder" : e.Name, e.IsFolder ? 1 : 0, iconPx, px) != 0)
        {
            pic = Pixels.ToBitmap(px, iconPx, iconPx);
        }
        if (pic != null)
        {
            using (pic) g.DrawImage(pic, Fit(pic.Size, box));
        }
        return b;
    }

    /// Two lines at most, word-wrapped, ending in an ellipsis: how Explorer labels desktop icons.
    public static Bitmap Label(string name, float scale, float widthPts)
    {
        int w = (int)MathF.Round(LabelPts.Width * scale), h = (int)MathF.Round(LabelPts.Height * scale);
        var b = new Bitmap(w, h, PixelFormat.Format32bppPArgb);
        using var g = Graphics.FromImage(b);
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using var font = new Font(SystemFonts.IconTitleFont?.FontFamily ?? FontFamily.GenericSansSerif, 12f * scale, FontStyle.Regular, GraphicsUnit.Pixel);
        using var fmt = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Near, Trimming = StringTrimming.EllipsisCharacter };
        fmt.FormatFlags |= StringFormatFlags.LineLimit;
        float tw = Math.Min(widthPts, LabelPts.Width - 4) * scale;
        float lineH = font.GetHeight(g);
        var rect = new RectangleF((w - tw) / 2, 0, tw, Math.Min(h, lineH * 2 + 1));
        // A soft dark shadow, so the white text reads on any wallpaper.
        using (var sh = new SolidBrush(Color.FromArgb(70, 0, 0, 0)))
        {
            foreach (var (dx, dy) in new[] { (0f, 1f), (1f, 1f), (-1f, 1f), (0f, 2f), (0f, 0f) })
            {
                var r = rect; r.Offset(dx * scale, dy * scale);
                g.DrawString(name, font, sh, r, fmt);
            }
        }
        g.DrawString(name, font, Brushes.White, rect, fmt);
        return b;
    }

    public static (float r, float g, float b) Average(Pixels p)
    {
        double r = 0, g = 0, bl = 0, a = 0;
        for (int i = 0; i < p.Px.Length; i += 3)
        {
            uint c = p.Px[i];
            bl += c & 0xff; g += (c >> 8) & 0xff; r += (c >> 16) & 0xff; a += c >> 24;
        }
        a = Math.Max(a, 1);
        return ((float)(r / a), (float)(g / a), (float)(bl / a));
    }

    public static Bitmap Logo()
    {
        int w = 512, h = 180;
        var b = new Bitmap(w, h, PixelFormat.Format32bppPArgb);
        using var g = Graphics.FromImage(b);
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        using var font = new Font("Segoe UI Semibold", 92f, FontStyle.Regular, GraphicsUnit.Pixel);
        using var fmt = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
        g.DrawString("robodust", font, Brushes.White, new RectangleF(0, 0, w, h), fmt);
        return b;
    }
}

/// The wallpaper as Windows draws it, rebuilt from its settings: picture, fit and background colour.
internal static class Wallpaper
{
    public static Bitmap Compose(Size size)
    {
        var b = new Bitmap(size.Width, size.Height, PixelFormat.Format32bppPArgb);
        using var g = Sprites.Hq(b);
        g.Clear(BackgroundColor());
        string? path = null;
        string style = "10", tile = "0";
        try
        {
            using var k = Registry.CurrentUser.OpenSubKey(@"Control Panel\Desktop");
            path = k?.GetValue("WallPaper") as string;
            style = k?.GetValue("WallpaperStyle") as string ?? "10";
            tile = k?.GetValue("TileWallpaper") as string ?? "0";
        }
        catch { }
        string transcoded = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), @"Microsoft\Windows\Themes\TranscodedWallpaper");
        if (string.IsNullOrEmpty(path) || !File.Exists(path)) path = File.Exists(transcoded) ? transcoded : null;
        Image? img = null;
        try { if (path != null) img = Image.FromStream(new MemoryStream(File.ReadAllBytes(path))); }
        catch { img = null; }
        if (img == null)
        {
            if (BackgroundColor() == Color.Black)
            {
                using var grad = new LinearGradientBrush(new Point(0, 0), new Point(size.Width, size.Height), Color.FromArgb(33, 56, 107), Color.FromArgb(107, 82, 128));
                g.FillRectangle(grad, 0, 0, size.Width, size.Height);
            }
            return b;
        }
        using (img)
        {
            float W = size.Width, H = size.Height, iw = img.Width, ih = img.Height;
            if (tile == "1")
            {
                using var tb = new TextureBrush(img);
                g.FillRectangle(tb, 0, 0, W, H);
            }
            else
            {
                RectangleF r = style switch
                {
                    "0" => new RectangleF((W - iw) / 2, (H - ih) / 2, iw, ih),                   // centre
                    "2" => new RectangleF(0, 0, W, H),                                          // stretch
                    "6" => Scaled(Math.Min(W / iw, H / ih)),                                     // fit
                    _ => Scaled(Math.Max(W / iw, H / ih)),                                        // fill, span
                };
                g.DrawImage(img, r);
                RectangleF Scaled(float k) => new((W - iw * k) / 2, (H - ih * k) / 2, iw * k, ih * k);
            }
        }
        return b;
    }

    static Color BackgroundColor()
    {
        try
        {
            using var k = Registry.CurrentUser.OpenSubKey(@"Control Panel\Colors");
            if (k?.GetValue("Background") is string s)
            {
                var p = s.Split(' ', StringSplitOptions.RemoveEmptyEntries);
                if (p.Length == 3) return Color.FromArgb(int.Parse(p[0]), int.Parse(p[1]), int.Parse(p[2]));
            }
        }
        catch { }
        return Color.Black;
    }
}
