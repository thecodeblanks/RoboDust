using System.Drawing;
using System.Runtime.InteropServices;

namespace RoboDust;

/// The control panel. A port of PanelView in Panel.swift from RoboDust for macOS by Raufan.
/// It is rebuilt whenever what it shows changes shape, and its live numbers update in place.
internal sealed class PanelForm : Form
{
    const int ContentW = 332;     // 372 wide, 20 padding each side, as in the original
    readonly AppController m;
    readonly FlowLayoutPanel flow;
    string key = "";

    // Live parts, refreshed at 15 Hz.
    Label? subtitle, collectedBig, collectedSmall, bytesBig, timeBig, countdownTitle, preparedText, questionLabel;
    Meter? battery, bin, progress;
    MapView? map;
    PanelButton? decideButton;

    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int v, int size);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr w, IntPtr l);
    const int WM_SETREDRAW = 0x000B;

    public PanelForm(AppController model)
    {
        m = model;
        Text = "RoboDust";
        Icon = AppController.AppIcon();
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        TopMost = true;
        BackColor = Theme.Back;
        ForeColor = Theme.Text;
        KeyPreview = true;
        StartPosition = FormStartPosition.Manual;
        AutoScaleMode = AutoScaleMode.None;
        flow = new FlowLayoutPanel
        {
            FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink,
            BackColor = Theme.Back, Location = new Point(S(20), S(20)), Margin = Padding.Empty, Padding = Padding.Empty,
        };
        Controls.Add(flow);
        Rebuild();
        var work = (Screen.PrimaryScreen ?? Screen.AllScreens[0]).WorkingArea;
        // Top right, where the original opens from the menu bar. The dock sits on the bottom wall, so it stays in view.
        Location = new Point(work.Right - Width - S(28), work.Top + S(28));
    }

    int S(float v) => (int)MathF.Round(v * DeviceDpi / 96f);

    protected override void OnHandleCreated(EventArgs e)
    {
        base.OnHandleCreated(e);
        int on = 1;
        DwmSetWindowAttribute(Handle, 20, ref on, 4);    // dark title bar
    }

    // Closing hides it: RoboDust stays in the notification area.
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (e.CloseReason == CloseReason.UserClosing) { e.Cancel = true; Hide(); }
        base.OnFormClosing(e);
    }

    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        if (m.Stage == Stage.Running && !m.Applying)
        {
            if (keyData == Keys.Escape) { m.StopAndRestore(); return true; }
            if (keyData == Keys.Space) { m.TogglePause(); return true; }
        }
        if (keyData == Keys.Enter && m.Stage == Stage.Ready && m.Result == null) { m.Start(); return true; }
        return base.ProcessCmdKey(ref msg, keyData);
    }

    bool AwaitingChoice => m.Phase == Phase.Done && m.Mode != CleanMode.Tidy && !m.SkipFinalClick && m.Outcome == null && !m.Applying;
    int SelectedCount => m.Total - m.Excluded.Count;

    public void Sync(bool structural)
    {
        string k = string.Join("|", L.Tr, m.Stage, m.Phase, m.Outcome, m.Applying, m.DeleteCountdown != null, m.Result, m.Support, m.RealSource,
            m.Mode, m.SkipFinalClick, m.ClearWindows, m.HasCat, m.Note, m.ReviewOpen, m.Paused, m.Muted, AwaitingChoice, m.RealRun);
        if (k != key) Rebuild();
        UpdateLive();
    }

    void UpdateLive()
    {
        if (subtitle != null) subtitle.Text = m.Stage == Stage.Running ? L.T(m.Status) : L.T("Robot vacuum for your desktop");
        if (m.Stage == Stage.Preparing && progress != null && preparedText != null)
        {
            progress.Set(m.Prepared / (float)Math.Max(m.PrepareTotal, 1), "", Theme.Accent);
            preparedText.Text = L.F("{0} of {1}", m.Prepared, m.PrepareTotal);
        }
        if (m.Stage != Stage.Running) return;
        map?.Refresh(m.Phase == Phase.Scanning);
        battery?.Set(m.Battery, $"{(int)(m.Battery * 100)}%", Theme.Green);
        bin?.Set(m.Bin, $"{(int)(Math.Min(m.Bin, 1) * 100)}%", m.Bin > 0.85f ? Theme.Orange : Theme.Accent);
        if (collectedBig != null) collectedBig.Text = m.Collected.ToString();
        if (collectedSmall != null) collectedSmall.Text = L.F("of {0} items", m.Total);
        if (bytesBig != null) bytesBig.Text = Bytes(m.CollectedBytes);
        if (timeBig != null) { int s = (int)m.RunTime; timeBig.Text = $"{s / 60}:{s % 60:00}"; }
        if (countdownTitle != null && m.DeleteCountdown is int left) countdownTitle.Text = L.F("Deleting {0} items in {1}…", SelectedCount, left);
        if (questionLabel != null) questionLabel.Text = Question;
        if (decideButton != null) decideButton.Enabled = SelectedCount > 0;
    }

    public static string Bytes(long b)
    {
        string[] u = { L.T("bytes"), "KB", "MB", "GB", "TB" };
        if (b < 1000) return b == 1 ? L.T("1 byte") : $"{b} {u[0]}";
        double v = b; int i = 0;
        while (v >= 1000 && i < u.Length - 1) { v /= 1000; i++; }
        return v >= 100 || i <= 1 ? $"{v:0} {u[i]}" : $"{v:0.#} {u[i]}";
    }

    // MARK: - Building

    void Rebuild()
    {
        key = string.Join("|", L.Tr, m.Stage, m.Phase, m.Outcome, m.Applying, m.DeleteCountdown != null, m.Result, m.Support, m.RealSource,
            m.Mode, m.SkipFinalClick, m.ClearWindows, m.HasCat, m.Note, m.ReviewOpen, m.Paused, m.Muted, AwaitingChoice, m.RealRun);
        subtitle = collectedBig = collectedSmall = bytesBig = timeBig = countdownTitle = preparedText = questionLabel = null;
        battery = bin = progress = null; map = null; decideButton = null;
        // No drawing until the new content is in place, so it never flashes empty.
        bool redraw = IsHandleCreated && Visible;
        if (redraw) SendMessage(Handle, WM_SETREDRAW, IntPtr.Zero, IntPtr.Zero);
        SuspendLayout();
        flow.SuspendLayout();
        var old = flow.Controls.Cast<Control>().ToList();
        flow.Controls.Clear();
        foreach (var c in old) c.Dispose();

        Header();
        Gap(16);
        switch (m.Stage)
        {
            case Stage.Ready: Setup(); break;
            case Stage.Preparing: Preparing(); break;
            case Stage.Running: Running(); break;
        }
        flow.ResumeLayout(true);
        ClientSize = new Size(S(ContentW + 40), flow.PreferredSize.Height + S(40));
        if (Visible)
        {
            // Grow and shrink downwards with the content, never past the screen.
            var work = Screen.FromControl(this).WorkingArea;
            Top = Math.Max(work.Top, Math.Min(Top, work.Bottom - Height));
        }
        ResumeLayout(true);
        UpdateLive();
        if (redraw)
        {
            SendMessage(Handle, WM_SETREDRAW, (IntPtr)1, IntPtr.Zero);
            Invalidate(true);
            Update();
        }
    }

    void Add(Control c, int gapAfter = 0)
    {
        c.Margin = new Padding(0, 0, 0, S(gapAfter));
        flow.Controls.Add(c);
    }

    void Gap(int h) => Add(new Panel { Size = new Size(S(ContentW), S(h)), BackColor = Theme.Back });

    Label Text_(string text, float size, Color color, bool semibold = false, int width = ContentW)
    {
        return new Label
        {
            Text = text, Font = semibold ? Theme.Semibold(size) : Theme.Font(size), ForeColor = color, BackColor = Theme.Back,
            AutoSize = true, MaximumSize = new Size(S(width), 0), UseMnemonic = false, Margin = Padding.Empty,
        };
    }

    Control Box(int height, params Control[] stack)
    {
        // A vertical stack inside the content width.
        var p = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, BackColor = Theme.Back, Margin = Padding.Empty };
        foreach (var c in stack) p.Controls.Add(c);
        return p;
    }

    void Header()
    {
        var row = new Panel { Size = new Size(S(ContentW), S(36)), BackColor = Theme.Back };
        var glyph = new RobotGlyph { Bounds = new Rectangle(0, S(3), S(30), S(30)) };
        var title = Text_("RoboDust", 17, Theme.Text, true);
        title.Location = new Point(S(40), 0);
        subtitle = Text_("", 12, Theme.Secondary, width: ContentW - 80);
        subtitle.AutoSize = false; subtitle.AutoEllipsis = true;
        subtitle.Bounds = new Rectangle(S(40), S(21), S(ContentW - 74), S(17));
        row.Controls.AddRange(new Control[] { glyph, title, subtitle });
        GlyphButton b = m.Stage == Stage.Running
            ? new GlyphButton(m.Muted ? "" : "", L.T("Sound"), (_, _) => m.SetMuted(!m.Muted))
            : new GlyphButton("", L.T("About RoboDust"), (_, _) => m.About());
        b.Location = new Point(S(ContentW) - b.Width, S(5));
        row.Controls.Add(b);
        Add(row);
    }

    // MARK: Setup

    void Setup()
    {
        if (m.Result is { } r) { ResultCard(r); if (m.Support != SupportCard.Hidden) Gap(16); }
        if (m.Support != SupportCard.Hidden) SupportCardView();
        // After a clean, the result is all there is to look at. Done brings the settings back.
        if (m.Result == null && m.Support == SupportCard.Hidden) Settings();
        else if (m.Result == null) { Gap(16); Settings(); }
    }

    void Settings()
    {
        Add(Text_(L.T("Clean"), 12, Theme.Secondary, true), 7);
        var source = new Segmented(new[] { L.T("Sample mess"), L.T("My real desktop") }, m.RealSource ? 1 : 0) { Width = S(ContentW) };
        source.Changed += i => { m.RealSource = i == 1; m.Changed(); };
        Add(source, 16);

        Add(Text_(L.T("After cleaning"), 12, Theme.Secondary, true), 7);
        var mode = new Segmented(new[] { L.T("Tidy up"), L.T("Recycle Bin"), L.T("Delete") }, (int)m.Mode) { Width = S(ContentW) };
        mode.Changed += i => { m.Mode = (CleanMode)i; m.Changed(); };
        Add(mode, 7);
        string ask = m.SkipFinalClick ? "" : L.T(" RoboDust asks for a final click first.");
        string blurb = m.Mode switch
        {
            CleanMode.Tidy => L.T("Sorts everything into neat columns by type, automatically."),
            CleanMode.Trash => L.T("Moves everything to the Recycle Bin, where you can still get it back.") + ask,
            _ => L.T("Permanently deletes everything.") + ask,
        };
        Add(Text_(blurb, 12, Theme.Secondary), m.Mode != CleanMode.Tidy ? 10 : 16);
        if (m.Mode != CleanMode.Tidy)
        {
            var skip = new Toggle(L.T("Don't ask me, just clean up"), m.SkipFinalClick) { Width = S(ContentW) };
            skip.Changed += v => { m.SkipFinalClick = v; m.Changed(); };
            Add(skip, m.Mode == CleanMode.Delete && m.SkipFinalClick ? 6 : 16);
            if (m.Mode == CleanMode.Delete && m.SkipFinalClick)
                Add(Text_(L.T("With no final click, RoboDust will permanently delete everything it collects after a 10-second countdown."), 12, Theme.Orange), 16);
        }
        var clear = new Toggle(L.T("Clear my windows so I can watch"), m.ClearWindows) { Width = S(ContentW) };
        clear.Changed += v => { m.ClearWindows = v; m.Changed(); };
        Add(clear, 16);
        var cat = new Toggle(L.T("I have a cat"), m.HasCat) { Width = S(ContentW) };
        cat.Changed += v => { m.HasCat = v; m.Changed(); };
        Add(cat, 16);
        if (m.Note is { } n) Add(Text_(n, 12, Theme.Orange), 16);
        Add(new PanelButton(L.T("Start cleaning"), PanelButton.Kind.Primary, (_, _) => m.Start()) { Width = S(ContentW) }, 16);

        string foot;
        if (!m.RealSource) foot = L.T("The sample mess is made up, so nothing real is touched.");
        else foot = m.Mode switch
        {
            CleanMode.Tidy => L.T("RoboDust will rearrange your real desktop icons. Your files don't move."),
            CleanMode.Trash => L.T("RoboDust will move your real files to the Recycle Bin. It leaves anything locked, just changed, a shortcut, or a code project alone."),
            _ => L.T("RoboDust will permanently delete your real files. It leaves anything locked, just changed, a shortcut, or a code project alone."),
        };
        var row = new Panel { Width = S(ContentW), BackColor = Theme.Back };
        var icon = Text_(m.RealSource ? "⚠" : "🛡", 12, m.RealSource ? Theme.Orange : Theme.Accent);
        icon.Location = new Point(0, 0);
        var text = Text_(foot, 12, Theme.Secondary, width: ContentW - 24);
        text.Location = new Point(S(22), 0);
        row.Controls.Add(icon); row.Controls.Add(text);
        row.Height = text.PreferredHeight;
        Add(row);
    }

    void SupportCardView()
    {
        var card = new Card(Theme.Mix(Theme.Amber, 0.08f, Theme.Back), Theme.Mix(Theme.Amber, 0.75f, Theme.Back)) { Width = S(ContentW) };
        var inner = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, BackColor = card.Fill, Location = new Point(S(12), S(12)) };
        int w = ContentW - 24;
        Label Line(string bold, string rest)
        {
            var l = Text_(bold + rest, 13, Theme.Text, width: w);
            l.BackColor = card.Fill;
            l.Margin = new Padding(0, 0, 0, S(10));
            return l;
        }
        PanelButton Btn(string t, EventHandler h) { var b = new PanelButton(t, PanelButton.Kind.Quiet, h) { Width = S(w), BackColor = card.Fill }; b.Margin = new Padding(0, 0, 0, S(8)); return b; }
        if (m.Support == SupportCard.Thanked)
        {
            inner.Controls.Add(Line(L.T("Thank you!"), L.T(" That means a lot to one small robot.")));
            inner.Controls.Add(Btn(L.T("Close"), (_, _) => m.SupportClicked(null)));
        }
        else
        {
            inner.Controls.Add(Line(L.T("Made you smile?"), L.T(" A star on GitHub or a coffee helps CodeBlanks keep RoboDust for Windows going. The original was made by Raufan for the Mac.")));
            inner.Controls.Add(Btn(L.T("★  Star on GitHub"), (_, _) => m.SupportClicked(AppController.RepoUrl)));
            inner.Controls.Add(Btn(L.T("Buy CodeBlanks a coffee"), (_, _) => m.SupportClicked(AppController.CoffeeUrl)));
            var no = Text_(L.T("No thanks"), 13, Theme.Secondary, width: w);
            no.AutoSize = false; no.Size = new Size(S(w), S(40)); no.TextAlign = ContentAlignment.MiddleCenter; no.Cursor = Cursors.Hand;
            no.BackColor = card.Fill;
            no.Click += (_, _) => m.SupportClicked(null);
            inner.Controls.Add(no);
        }
        card.Controls.Add(inner);
        card.Height = inner.PreferredSize.Height + S(16);
        Add(card);
    }

    void ResultCard(RunResult r)
    {
        var fill = Theme.Mix(Color.White, 0.06f, Theme.Back);
        var card = new Card(fill, Color.Empty) { Width = S(ContentW) };
        var inner = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, BackColor = fill, Location = new Point(S(12), S(12)) };
        int w = ContentW - 24;
        var title = Text_(r.Title, 13, r.IsError ? Theme.Orange : Theme.Text, true, w);
        title.BackColor = fill; title.Margin = new Padding(0, 0, 0, S(8));
        inner.Controls.Add(title);
        if (r.Detail is { } d)
        {
            var dl = Text_(d, 12, Theme.Secondary, width: w);
            dl.BackColor = fill; dl.Margin = new Padding(0, 0, 0, S(8));
            inner.Controls.Add(dl);
        }
        var row = new Panel { Size = new Size(S(w), S(36)), BackColor = fill };
        int bw = r.CanUndo ? (S(w) - S(8)) / 2 : S(w);
        int x = 0;
        if (r.CanUndo) { row.Controls.Add(new PanelButton(L.T("Undo"), PanelButton.Kind.Quiet, (_, _) => m.Undo()) { Bounds = new Rectangle(0, 0, bw, S(36)), BackColor = fill }); x = bw + S(8); }
        row.Controls.Add(new PanelButton(L.T("Done"), PanelButton.Kind.Quiet, (_, _) => m.DismissResult()) { Bounds = new Rectangle(x, 0, bw, S(36)), BackColor = fill });
        inner.Controls.Add(row);
        card.Controls.Add(inner);
        card.Height = inner.PreferredSize.Height + S(20);
        Add(card);
    }

    void Preparing()
    {
        Add(Text_(L.T("Copying your icons…"), 13, Theme.Text), 10);
        progress = new Meter { Bare = true, Size = new Size(S(ContentW), S(8)) };
        Add(progress, 10);
        preparedText = Text_("", 12, Theme.Secondary);
        Add(preparedText);
    }

    // MARK: Running

    void Running()
    {
        map = new MapView { Size = new Size(S(ContentW), S(190)) };
        Add(map, 14);
        var meters = new Panel { Size = new Size(S(ContentW), S(26)), BackColor = Theme.Back };
        int half = (S(ContentW) - S(18)) / 2;
        battery = new Meter { Title = L.T("Battery"), Bounds = new Rectangle(0, 0, half, S(26)) };
        bin = new Meter { Title = L.T("Bin"), Bounds = new Rectangle(half + S(18), 0, half, S(26)) };
        meters.Controls.Add(battery); meters.Controls.Add(bin);
        Add(meters, 14);

        var stats = new Panel { Size = new Size(S(ContentW), S(40)), BackColor = Theme.Back };
        (Label big, Label small) Stat(int x, string small, ContentAlignment align)
        {
            var b = Text_("", 15, Theme.Text, true); b.AutoSize = false; b.Bounds = new Rectangle(x, 0, S(110), S(22)); b.TextAlign = align;
            var s = Text_(small, 11, Theme.Secondary); s.AutoSize = false; s.Bounds = new Rectangle(x, S(22), S(110), S(17)); s.TextAlign = align;
            stats.Controls.Add(b); stats.Controls.Add(s);
            return (b, s);
        }
        (collectedBig, collectedSmall) = Stat(0, "", ContentAlignment.TopLeft);
        (bytesBig, _) = Stat((S(ContentW) - S(110)) / 2, L.T("collected"), ContentAlignment.TopCenter);
        (timeBig, _) = Stat(S(ContentW) - S(110), L.T("elapsed"), ContentAlignment.TopRight);
        Add(stats, 14);
        RunControls();
    }

    string Question => m.Mode == CleanMode.Delete ? L.F("Permanently delete {0} items?", SelectedCount) : L.F("Move {0} items to the Recycle Bin?", SelectedCount);

    void RunControls()
    {
        PanelButton Wide(string t, PanelButton.Kind k, Action a) => new(t, k, (_, _) => a()) { Width = S(ContentW) };
        if (m.DeleteCountdown != null)
        {
            countdownTitle = Text_("", 13, Theme.Text, true);
            Add(countdownTitle, 4);
            Add(Text_(L.T("This can't be undone once it starts."), 12, Theme.Secondary), 14);
            Add(Wide(L.T("Stop and put everything back"), PanelButton.Kind.Primary, m.CancelCountdown));
        }
        else if (m.Applying)
        {
            string t = L.T(m.Outcome == CleanMode.Delete ? "Deleting…" : m.Outcome == CleanMode.Trash ? "Moving to the Recycle Bin…" : "Arranging your icons…");
            Add(Text_("◌  " + t, 13, Theme.Text));
        }
        else if (AwaitingChoice) Decision();
        else if (m.RealRun && m.Phase is Phase.Done or Phase.Tidying or Phase.Tidied)
        {
            if (m.Phase != Phase.Done || (m.Outcome == null && m.Mode == CleanMode.Tidy))
                Add(Text_(L.T("Sorting your icons into columns…"), 13, Theme.Text));
        }
        else if (m.Phase is Phase.Done or Phase.Tidying or Phase.Tidied)
        {
            string title = m.Outcome switch
            {
                CleanMode.Trash => L.F("{0} items moved to the Recycle Bin", m.Total),
                CleanMode.Delete => L.F("{0} items deleted", m.Total),
                _ => L.T("Sorted into columns"),
            };
            Add(Text_(title, 13, Theme.Text, true), 4);
            Add(Text_(L.T("That was the sample mess, so nothing real changed. Put everything back to finish."), 12, Theme.Secondary), 14);
            Add(Wide(L.T("Put everything back"), PanelButton.Kind.Primary, m.PutBack));
        }
        else if (m.Phase is Phase.PuttingBack or Phase.Leaving or Phase.Finished) { }
        else
        {
            var row = new Panel { Size = new Size(S(ContentW), S(36)), BackColor = Theme.Back };
            int half = (S(ContentW) - S(8)) / 2;
            row.Controls.Add(new PanelButton(L.T(m.Paused ? "▶  Resume" : "❚❚  Pause"), PanelButton.Kind.Quiet, (_, _) => m.TogglePause()) { Bounds = new Rectangle(0, 0, half, S(36)) });
            row.Controls.Add(new PanelButton(L.T("✕  Stop"), PanelButton.Kind.Quiet, (_, _) => m.StopAndRestore()) { Bounds = new Rectangle(half + S(8), 0, half, S(36)) });
            Add(row, 14);
            Add(Text_(L.T(m.RealRun ? "Stopping before the end changes nothing. Esc works too." : "Esc stops and brings your desktop back. Try dragging the robot, or throwing an icon at it."), 12, Theme.Secondary));
        }
    }

    void Decision()
    {
        questionLabel = Text_(Question, 13, Theme.Text, true);
        Add(questionLabel, 4);
        string body;
        if (!m.RealRun) body = L.T("This is the sample mess, so nothing real will change.");
        else
        {
            var parts = new List<string>();
            if (m.FileBytes > 0) parts.Add(L.F("{0} in files", Bytes(m.FileBytes)));
            if (m.FolderCount > 0) parts.Add(L.Items(m.FolderCount, "{0} folder", "{0} folders"));
            body = parts.Count > 0 ? string.Join(L.T(", plus "), parts) + ". " : "";
            body += L.T(m.Mode == CleanMode.Delete ? "This can't be undone." : "You can get them back from the Recycle Bin.");
            if (m.LeftAlone > 0) body += " " + L.F("{0} left alone for safety.", m.LeftAlone);
        }
        Add(Text_(body, 12, Theme.Secondary), m.RealRun && m.UsesCloud ? 4 : 12);
        if (m.RealRun && m.UsesCloud)
            Add(Text_(L.T("Your Desktop syncs with OneDrive, so these will also go from your other devices."), 12, Theme.Orange), 12);
        if (m.RealRun)
        {
            var disclose = Text_((m.ReviewOpen ? "▾  " : "▸  ") + L.T("Review items"), 12, Theme.Text, true);
            disclose.Cursor = Cursors.Hand;
            disclose.Click += (_, _) => { m.ReviewOpen = !m.ReviewOpen; m.Changed(); };
            Add(disclose, 8);
            if (m.ReviewOpen)
            {
                var list = new FlowLayoutPanel
                {
                    FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoScroll = true, BackColor = Theme.Mix(Color.White, 0.04f, Theme.Back),
                    Size = new Size(S(ContentW), S(170)),
                };
                foreach (var (index, name) in m.ReviewRows)
                {
                    var cb = new CheckBox
                    {
                        Text = name, Checked = !m.Excluded.Contains(index), ForeColor = Theme.Text, BackColor = list.BackColor, Font = Theme.Font(12),
                        AutoSize = false, Size = new Size(S(ContentW - 24), S(22)), AutoEllipsis = true, UseMnemonic = false, FlatStyle = FlatStyle.Flat,
                        Margin = new Padding(S(4), 0, 0, 0),
                    };
                    cb.FlatAppearance.BorderColor = Theme.Secondary;
                    int i = index;
                    cb.CheckedChanged += (_, _) => { if (cb.Checked) m.Excluded.Remove(i); else m.Excluded.Add(i); UpdateLive(); };
                    list.Controls.Add(cb);
                }
                Add(list, 12);
            }
        }
        decideButton = m.Mode == CleanMode.Delete
            ? new PanelButton(L.T("Delete permanently"), PanelButton.Kind.Danger, (_, _) => m.Choose(CleanMode.Delete)) { Width = S(ContentW) }
            : new PanelButton(L.T("Move to Recycle Bin"), PanelButton.Kind.Primary, (_, _) => m.Choose(CleanMode.Trash)) { Width = S(ContentW) };
        Add(decideButton, 8);
        Add(new PanelButton(L.T("Put everything back"), PanelButton.Kind.Quiet, (_, _) => m.PutBack()) { Width = S(ContentW) });
    }
}
