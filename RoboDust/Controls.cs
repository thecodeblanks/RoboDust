using System.Drawing;
using System.Drawing.Drawing2D;

namespace RoboDust;

/// The panel's palette and drawing helpers, taken from Panel.swift.
internal static class Theme
{
    public static readonly Color Back = Color.FromArgb(23, 23, 23);
    public static readonly Color Accent = Color.FromArgb(92, 214, 250);
    public static readonly Color Amber = Color.FromArgb(250, 184, 51);
    public static readonly Color Orange = Color.FromArgb(255, 159, 10);
    public static readonly Color Text = Color.FromArgb(242, 242, 242);
    public static readonly Color Secondary = Color.FromArgb(152, 152, 157);
    public static readonly Color Green = Color.FromArgb(107, 230, 140);

    public static Color Mix(Color over, float alpha, Color under) =>
        Color.FromArgb((int)(under.R + (over.R - under.R) * alpha), (int)(under.G + (over.G - under.G) * alpha), (int)(under.B + (over.B - under.B) * alpha));

    public static GraphicsPath Round(RectangleF r, float radius)
    {
        var p = new GraphicsPath();
        float d = Math.Min(radius * 2, Math.Min(r.Width, r.Height));
        if (d <= 0) { p.AddRectangle(r); return p; }
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    public static Font Font(float size, FontStyle style = FontStyle.Regular) => new("Segoe UI", size * 0.75f, style, GraphicsUnit.Point);
    public static Font Semibold(float size) => new("Segoe UI Semibold", size * 0.75f, FontStyle.Regular, GraphicsUnit.Point);
}

/// A control that paints itself on the panel's background, without flicker.
internal abstract class Painted : Control
{
    protected Painted()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
        BackColor = Theme.Back;
        ForeColor = Theme.Text;
    }
    protected float S(float v) => v * DeviceDpi / 96f;
}

internal sealed class PanelButton : Painted
{
    public enum Kind { Primary, Danger, Quiet }
    public Kind Style;
    bool down, hover;

    public PanelButton(string text, Kind kind, EventHandler click)
    {
        Text = text; Style = kind; Click += click;
        Font = Theme.Semibold(14);
        Cursor = Cursors.Hand;
        Height = (int)S(36);
        TabStop = false;
    }

    protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
    protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
    protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { hover = false; down = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
        Color fill = Style switch
        {
            Kind.Primary => Theme.Accent,
            Kind.Danger => Theme.Mix(Color.FromArgb(255, 69, 59), 0.14f, Theme.Back),
            _ => Theme.Mix(Color.White, hover ? 0.14f : 0.1f, Theme.Back),
        };
        Color fore = Style switch { Kind.Primary => Color.Black, Kind.Danger => Color.FromArgb(255, 140, 133), _ => Color.White };
        float k = !Enabled ? 0.4f : down ? 0.75f : 1f;
        fill = Theme.Mix(fill, k, Theme.Back);
        fore = Theme.Mix(fore, k, fill);
        var r = new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f);
        using var path = Theme.Round(r, S(9));
        using (var b = new SolidBrush(fill)) g.FillPath(b, path);
        if (Style == Kind.Danger)
        {
            using var pen = new Pen(Theme.Mix(Color.FromArgb(255, 102, 92), 0.5f * k, Theme.Back), 1);
            g.DrawPath(pen, path);
        }
        TextRenderer.DrawText(g, Text, Font, ClientRectangle, fore, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine);
    }
}

/// A segmented picker: one of a few options, side by side.
internal sealed class Segmented : Painted
{
    readonly string[] options;
    int selected;
    public event Action<int>? Changed;
    public int Selected { get => selected; set { selected = value; Invalidate(); } }

    public Segmented(string[] options, int selected)
    {
        this.options = options; this.selected = selected;
        Font = Theme.Font(13);
        Height = (int)S(28);
        Cursor = Cursors.Hand;
    }

    protected override void OnMouseDown(MouseEventArgs e)
    {
        int i = Math.Clamp(e.X * options.Length / Math.Max(Width, 1), 0, options.Length - 1);
        if (i != selected) { selected = i; Invalidate(); Changed?.Invoke(i); }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (var path = Theme.Round(new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f), S(7)))
        using (var b = new SolidBrush(Theme.Mix(Color.White, 0.09f, Theme.Back))) g.FillPath(b, path);
        float w = (Width - S(4)) / options.Length;
        var sel = new RectangleF(S(2) + selected * w, S(2), w, Height - S(4));
        using (var path = Theme.Round(sel, S(5)))
        using (var b = new SolidBrush(Theme.Mix(Color.White, 0.26f, Theme.Back))) g.FillPath(b, path);
        for (int i = 0; i < options.Length; i++)
        {
            var r = Rectangle.Round(new RectangleF(S(2) + i * w, 0, w, Height));
            TextRenderer.DrawText(g, options[i], Font, r, Theme.Text, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.EndEllipsis);
        }
    }
}

/// A small on/off switch with its label on the left.
internal sealed class Toggle : Painted
{
    bool on;
    public event Action<bool>? Changed;
    public bool On { get => on; set { on = value; Invalidate(); } }

    public Toggle(string text, bool on)
    {
        Text = text; this.on = on;
        Font = Theme.Font(13);
        Height = (int)S(22);
        Cursor = Cursors.Hand;
    }

    protected override void OnMouseDown(MouseEventArgs e) { on = !on; Invalidate(); Changed?.Invoke(on); }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float sw = S(32), sh = S(18);
        var track = new RectangleF(Width - sw - 1, (Height - sh) / 2, sw, sh);
        using (var path = Theme.Round(track, sh / 2))
        using (var b = new SolidBrush(on ? Theme.Accent : Theme.Mix(Color.White, 0.2f, Theme.Back))) g.FillPath(b, path);
        float d = sh - S(4);
        float x = on ? track.Right - d - S(2) : track.X + S(2);
        g.FillEllipse(Brushes.White, x, track.Y + S(2), d, d);
        var tr = new Rectangle(0, 0, (int)(Width - sw - S(8)), Height);
        TextRenderer.DrawText(g, Text, Font, tr, Theme.Text, TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.EndEllipsis);
    }
}

/// A thin capsule bar with a title and value above it: battery, bin, progress.
internal sealed class Meter : Painted
{
    public string Title = "", Value = "";
    public float Fraction;
    public Color Tint = Theme.Accent;
    public bool Bare;    // just the bar, no text

    public Meter() { Font = Theme.Font(12); }
    public void Set(float fraction, string value, Color tint) { Fraction = fraction; Value = value; Tint = tint; Invalidate(); }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float barH = S(5);
        if (!Bare)
        {
            TextRenderer.DrawText(g, Title, Font, new Point(0, 0), Theme.Secondary);
            var sz = TextRenderer.MeasureText(Value, Font);
            TextRenderer.DrawText(g, Value, Font, new Point(Width - sz.Width, 0), Theme.Text);
        }
        var r = new RectangleF(0, Height - barH - 1, Width - 1, barH);
        using (var path = Theme.Round(r, barH / 2))
        using (var b = new SolidBrush(Theme.Mix(Color.White, 0.1f, Theme.Back))) g.FillPath(b, path);
        float f = Math.Clamp(Fraction, 0, 1);
        if (f > 0.001f)
        {
            using var path = Theme.Round(new RectangleF(r.X, r.Y, Math.Max(r.Width * f, barH), r.Height), barH / 2);
            using var b = new SolidBrush(Tint);
            g.FillPath(b, path);
        }
    }
}

/// The floor plan, like the one in a real robot's phone app. Draws only what lidar has "seen".
internal sealed class MapView : Painted
{
    Native.Map map;
    float[] trail = new float[3200];
    Native.MapItem[] items = new Native.MapItem[4096];
    bool have;
    public bool Mapping;

    public MapView() { Font = Theme.Font(11, FontStyle.Bold); }

    public void Refresh(bool mapping)
    {
        Mapping = mapping;
        have = Native.rd_get_map(out map, trail, trail.Length / 2, items, items.Length) != 0;
        Invalidate();
    }

    static Color KindColor(int k) => k switch
    {
        0 => Color.FromArgb(102, 179, 255),
        1 => Color.FromArgb(255, 184, 102),
        2 => Color.FromArgb(255, 115, 128),
        3 => Color.FromArgb(230, 230, 230),
        4 => Color.FromArgb(204, 153, 255),
        5 => Color.FromArgb(128, 242, 179),
        _ => Color.FromArgb(153, 153, 153),
    };

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        if (!have || map.W <= 0 || map.H <= 0) return;
        float k = Math.Min(Width / map.W, Height / map.H);
        float w = map.W * k, h = map.H * k;
        float ox = (Width - w) / 2, oy = (Height - h) / 2;
        PointF P(float x, float y) => new(ox + x * k, oy + y * k);
        var frame = new RectangleF(ox, oy, w, h);
        using var shape = Theme.Round(frame, S(8));
        using (var b = new SolidBrush(Theme.Mix(Color.White, 0.05f, Theme.Back))) g.FillPath(b, shape);
        g.SetClip(shape);

        // Cleaned area: the path, stroked at robot width.
        if (map.TrailCount > 1)
        {
            var pts = new PointF[map.TrailCount];
            for (int i = 0; i < map.TrailCount; i++) pts[i] = P(trail[i * 2], trail[i * 2 + 1]);
            using var wide = new Pen(Theme.Mix(Theme.Accent, 0.16f, Theme.Back), Math.Max(map.R * 1.7f * k, 1)) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round };
            using var thin = new Pen(Theme.Mix(Theme.Accent, 0.65f, Theme.Back), 1) { LineJoin = LineJoin.Round };
            g.DrawLines(wide, pts);
            g.DrawLines(thin, pts);
        }
        // Dock.
        var dock = P(map.DockX, map.DockY + map.R * 1.2f);
        using (var path = Theme.Round(new RectangleF(dock.X - S(10), dock.Y - S(6), S(20), S(12)), S(3)))
        using (var b = new SolidBrush(Theme.Mix(Color.White, 0.75f, Theme.Back))) g.FillPath(b, path);
        // Items.
        for (int i = 0; i < map.ItemCount; i++)
        {
            var q = P(items[i].X, items[i].Y);
            using var b = new SolidBrush(KindColor(items[i].Kind));
            g.FillEllipse(b, q.X - S(1.6f), q.Y - S(1.6f), S(3.2f), S(3.2f));
        }
        // Robot.
        var rp = P(map.RobotX, map.RobotY);
        float rr = Math.Max(map.R * k, S(4));
        g.FillEllipse(Brushes.White, rp.X - rr, rp.Y - rr, rr * 2, rr * 2);
        using (var pen = new Pen(Color.Black, S(1.5f)))
            g.DrawLine(pen, rp, new PointF(rp.X + MathF.Cos(map.Heading) * rr, rp.Y + MathF.Sin(map.Heading) * rr));
        g.ResetClip();
        if (Mapping) TextRenderer.DrawText(g, L.T("Mapping"), Font, new Point((int)(ox + S(8)), (int)(oy + S(8))), Theme.Accent);
    }
}

/// Top-down glyph of the robot, for the header.
internal sealed class RobotGlyph : Painted
{
    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        float s = Math.Min(Width, Height) - 1;
        using (var b = new SolidBrush(Color.FromArgb(230, 230, 230))) g.FillEllipse(b, 0, 0, s, s);
        using (var b = new SolidBrush(Color.FromArgb(31, 31, 31))) g.FillEllipse(b, s * 0.15f, s * 0.15f, s * 0.7f, s * 0.7f);
        using (var b = new SolidBrush(Theme.Accent)) g.FillEllipse(b, s * 0.34f, s * 0.2f, s * 0.32f, s * 0.32f);
    }
}

/// An icon-only button for the header: info, sound.
internal sealed class GlyphButton : Painted
{
    public string Glyph;
    public GlyphButton(string glyph, string tip, EventHandler click)
    {
        Glyph = glyph; Click += click;
        Font = new Font("Segoe Fluent Icons", 10.5f, FontStyle.Regular, GraphicsUnit.Point);
        if (Font.Name != "Segoe Fluent Icons") Font = new Font("Segoe MDL2 Assets", 10.5f);
        Size = new Size((int)S(26), (int)S(26));
        Cursor = Cursors.Hand;
        new ToolTip().SetToolTip(this, tip);
    }
    protected override void OnPaint(PaintEventArgs e) =>
        TextRenderer.DrawText(e.Graphics, Glyph, Font, ClientRectangle, Theme.Secondary, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
}

/// The result and support cards: a rounded, tinted box around a few controls.
internal sealed class Card : Panel
{
    public Color Fill, Border = Color.Empty;
    public Card(Color fill, Color border)
    {
        Fill = fill; Border = border;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        BackColor = fill;
    }
    protected override void OnPaintBackground(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.Clear(Theme.Back);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = Theme.Round(new RectangleF(0.5f, 0.5f, Width - 1.5f, Height - 1.5f), 10 * DeviceDpi / 96f);
        using (var b = new SolidBrush(Fill)) g.FillPath(b, path);
        if (Border != Color.Empty) { using var pen = new Pen(Border, 1); g.DrawPath(pen, path); }
    }
}
