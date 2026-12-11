using System.Diagnostics;
using System.Drawing;
using System.Reflection;
using System.Runtime.InteropServices;

namespace RoboDust;

internal enum Stage { Ready, Preparing, Running }
internal enum Phase { Dropping, Undocking, Scanning, Cleaning, Hunting, Returning, Docking, Emptying, Done, Tidying, Tidied, PuttingBack, Leaving, Finished }
internal enum SupportCard { Hidden, Asking, Thanked }
internal sealed record RunResult(string Title, string? Detail = null, bool CanUndo = false, bool IsError = false);

/// Runs a clean from start to finish, and holds everything the panel shows.
/// A port of AppController and Model in App.swift from RoboDust for macOS by Raufan.
internal sealed class AppController : ApplicationContext
{
    readonly AppSettings settings;
    readonly NotifyIcon tray;
    readonly PanelForm panel;
    readonly System.Windows.Forms.Timer uiTimer = new() { Interval = 1000 / 15 };
    System.Windows.Forms.Timer? countdown;

    // Model.
    public Stage Stage = Stage.Ready;
    public bool RealSource;
    public CleanMode Mode { get => (CleanMode)settings.Mode; set { settings.Mode = (int)value; settings.Save(); } }
    public bool HasCat { get => settings.HasCat || catForDemo; set { settings.HasCat = value; settings.Save(); } }
    public bool SkipFinalClick { get => settings.SkipFinalClick; set { settings.SkipFinalClick = value; settings.Save(); } }
    public bool ClearWindows = true;
    readonly bool catForDemo;
    public bool Muted;
    public CleanMode? Outcome;
    public bool RealRun, Applying;
    public int? DeleteCountdown;
    public RunResult? Result;
    public SupportCard Support = SupportCard.Hidden;
    public HashSet<int> Excluded = new();
    public bool ReviewOpen;
    public long FileBytes;
    public int FolderCount, LeftAlone;
    public bool UsesCloud;
    public List<(int index, string name)> ReviewRows = new();
    public int Prepared, PrepareTotal;
    public string? Note;
    // Live.
    public string Status = "";
    public Phase Phase = Phase.Dropping;
    public bool Paused;
    public float Battery = 1, Bin;
    public int Collected, Total;
    public long CollectedBytes, TotalBytes;
    public float RunTime;

    // The run.
    List<DeskEntry> entries = new();
    DeskLayout layout = new();
    Rectangle monitor;
    float scale = 1;
    bool running, actionStarted;
    Action? undoAction;

    public AppController(AppSettings settings, bool demo = false, bool cat = false)
    {
        this.settings = settings;
        L.Set(settings.Language);
        catForDemo = demo && cat;
        LoadMeows();
        panel = new PanelForm(this);
        tray = new NotifyIcon { Icon = AppIcon(), Text = "RoboDust", Visible = true };
        tray.ContextMenuStrip = new ContextMenuStrip();
        BuildMenu();
        tray.MouseClick += (_, e) => { if (e.Button == MouseButtons.Left) ShowPanel(); };
        uiTimer.Tick += (_, _) => SyncUI();
        if (demo) panel.Shown += (_, _) => { RealSource = false; ClearWindows = false; Start(); };
        panel.Show();
        panel.Activate();
    }

    /// The Windows port's own repository, where the support card's star goes.
    public const string RepoUrl = "https://github.com/thecodeblanks/RoboDust";
    /// CodeBlanks' Buy Me a Coffee page, where the support card's coffee goes.
    public const string CoffeeUrl = "https://buymeacoffee.com/codeblanks";

    void BuildMenu()
    {
        var menu = tray.ContextMenuStrip!;
        menu.Items.Clear();
        menu.Items.Add(L.T("About RoboDust"), null, (_, _) => About());
        menu.Items.Add(L.T("Show RoboDust"), null, (_, _) => ShowPanel());
        menu.Items.Add(L.T("Stop and restore desktop"), null, (_, _) => { if (!Applying) StopAndRestore(); });
        var lang = new ToolStripMenuItem(L.T("Language"));
        // Each language is named in itself, so it can be found whichever one is showing.
        foreach (var (code, name) in new[] { ("", L.T("Same as Windows")), ("en", "English"), ("tr", "Türkçe") })
        {
            var item = new ToolStripMenuItem(name) { Checked = settings.Language == code };
            item.Click += (_, _) => SetLanguage(code);
            lang.DropDownItems.Add(item);
        }
        menu.Items.Add(lang);
        menu.Items.Add(new ToolStripSeparator());
        menu.Items.Add(L.T("Quit"), null, (_, _) => Quit());
    }

    void SetLanguage(string code)
    {
        settings.Language = code;
        settings.Save();
        L.Set(code);
        BuildMenu();
        Changed();
    }

    public static Icon AppIcon()
    {
        using var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("codeblanks.ico");
        return s != null ? new Icon(s) : SystemIcons.Application;
    }

    static void LoadMeows()
    {
        // Four meows from one cat: Elix, recorded by Joseph Sardin for BigSoundBank (CC0).
        for (int n = 1; n <= 4; n++)
        {
            using var s = Assembly.GetExecutingAssembly().GetManifestResourceStream($"sounds/meow-{n}.wav");
            if (s == null) continue;
            using var ms = new MemoryStream();
            s.CopyTo(ms);
            byte[] b = ms.ToArray();
            int data = FindChunk(b, "data", out int size);
            if (data < 0) continue;
            short[] pcm = new short[size / 2];
            Buffer.BlockCopy(b, data, pcm, 0, pcm.Length * 2);
            Native.rd_set_meow(n - 1, pcm, pcm.Length);
        }
    }

    static int FindChunk(byte[] b, string id, out int size)
    {
        size = 0;
        for (int p = 12; p + 8 <= b.Length;)
        {
            string tag = System.Text.Encoding.ASCII.GetString(b, p, 4);
            int len = BitConverter.ToInt32(b, p + 4);
            if (tag == id) { size = Math.Min(len, b.Length - p - 8); return p + 8; }
            p += 8 + len + (len & 1);
        }
        return -1;
    }

    public void ShowPanelFromAnyThread()
    {
        if (panel.IsHandleCreated) panel.BeginInvoke(ShowPanel);
    }

    public void ShowPanel()
    {
        panel.Show();
        if (panel.WindowState == FormWindowState.Minimized) panel.WindowState = FormWindowState.Normal;
        panel.Activate();
    }

    void Quit()
    {
        if (Applying) return;
        Teardown();
        tray.Visible = false;
        ExitThread();
    }

    public void About()
    {
        string v = Assembly.GetExecutingAssembly().GetName().Version?.ToString(3) ?? "1.0.0";
        MessageBox.Show(panel,
            $"RoboDust for Windows {v}\n\n" +
            L.T("A robot vacuum for your desktop.") + "\n\n" +
            L.T("The original RoboDust for macOS was made by Muhammad Raufan Yusup (muhraufan.com), and this is a port of it, with thanks. Windows port by CodeBlanks.") + "\n\n" +
            RepoUrl + "\n\n" +
            L.T("Cat sounds: Elix, recorded by Joseph Sardin for BigSoundBank (CC0)."),
            L.T("About RoboDust"), MessageBoxButtons.OK, MessageBoxIcon.Information);
    }

    public void Changed() => panel.Sync(true);

    // MARK: - Run

    public async void Start()
    {
        if (Stage != Stage.Ready) return;
        Note = null; Result = null; Support = SupportCard.Hidden; undoAction = null;
        var screen = Screen.PrimaryScreen ?? Screen.AllScreens[0];
        monitor = screen.Bounds;
        using (var g = panel.CreateGraphics()) scale = g.DpiX / 96f;
        var sizePts = new SizeF(monitor.Width / scale, monitor.Height / scale);
        List<DeskEntry> list;
        layout = new DeskLayout();
        if (RealSource)
        {
            var read = Desk.Read(monitor, scale, out layout);
            if (read == null)
            {
                Note = L.T("RoboDust couldn't read your desktop from Explorer, so here's the sample mess.");
                RealSource = false;
                list = Desk.Sample(sizePts);
            }
            else if (read.Count == 0)
            {
                Note = L.T("Your desktop is already empty, so here's the sample mess instead.");
                list = Desk.Sample(sizePts);
            }
            else list = read;
        }
        else list = Desk.Sample(sizePts);

        Stage = Stage.Preparing;
        Prepared = 0; PrepareTotal = list.Count;
        Changed();

        int texPx = (int)MathF.Round(Sprites.IconPts * scale);
        int iconPx = list.Any(e => e.Path != null) ? layout.IconPx : (int)MathF.Round(48 * scale);
        iconPx = Math.Clamp(iconPx, 16, texPx);
        float labelW = list.Any(e => e.Path != null) ? layout.SpacingX / scale - 2 : 74;
        var icons = new Pixels[list.Count];
        var labels = new Pixels[list.Count];
        var colors = new (float r, float g, float b)[list.Count];
        int done = 0;
        var progress = new Progress<int>(n => { Prepared = Math.Max(Prepared, n); panel.Sync(false); });
        float sc = scale;
        await Task.Run(() =>
        {
            Parallel.For(0, list.Count, new ParallelOptions { MaxDegreeOfParallelism = 6 }, i =>
            {
                using (var b = Sprites.Icon(list[i], texPx, iconPx)) icons[i] = Pixels.From(b);
                using (var l = Sprites.Label(list[i].Name, sc, labelW)) labels[i] = Pixels.From(l);
                colors[i] = Sprites.Average(icons[i]);
                ((IProgress<int>)progress).Report(Interlocked.Increment(ref done));
            });
        });
        Launch(list, icons, labels, colors, iconPx);
    }

    void Launch(List<DeskEntry> list, Pixels[] icons, Pixels[] labels, (float r, float g, float b)[] colors, int iconPx)
    {
        entries = list;
        var screen = Screen.PrimaryScreen ?? Screen.AllScreens[0];
        Rectangle work = screen.WorkingArea;
        bool real = list.Any(e => e.Path != null);
        var mode = Mode;
        var flags = list.Select(e => e.Missing || (mode != CleanMode.Tidy && e.ProtectedReason != null)).ToArray();
        var collectable = Enumerable.Range(0, list.Count).Where(i => !flags[i]).ToList();
        Excluded = new();
        ReviewOpen = false;
        ReviewRows = collectable.Select(i => (i, list[i].Name)).ToList();
        FileBytes = collectable.Where(i => list[i].Kind != Kind.Folder).Sum(i => list[i].Bytes);
        FolderCount = collectable.Count(i => list[i].Kind == Kind.Folder);
        LeftAlone = list.Count - collectable.Count;
        UsesCloud = real && Desk.DesktopIsOneDrive;
        Total = collectable.Count;
        TotalBytes = collectable.Sum(i => list[i].Bytes);
        Outcome = null;
        actionStarted = false;
        RealRun = real;

        var native = list.Select((e, i) => new Native.Entry
        {
            Cx = e.Center.X, Cy = e.Center.Y, Bytes = e.Bytes, Kind = (int)e.Kind, IsProtected = flags[i] ? 1 : 0,
            R = colors[i].r, G = colors[i].g, B = colors[i].b,
        }).ToArray();
        uint[] iconData = Concat(icons), labelData = Concat(labels);
        Pixels wall, logo;
        using (var w = Wallpaper.Compose(monitor.Size)) wall = Pixels.From(w);
        using (var l = Sprites.Logo()) logo = Pixels.From(l);

        if (ClearWindows) WindowHider.Hide();
        // Label sits under the icon, the way Explorer draws it.
        float labelOffset = iconPx / scale / 2 + 2 + Sprites.LabelPts.Height / 2;
        var handles = new List<GCHandle>();
        IntPtr Pin(object o) { var h = GCHandle.Alloc(o, GCHandleType.Pinned); handles.Add(h); return h.AddrOfPinnedObject(); }
        var start = new Native.Start
        {
            MonX = monitor.X, MonY = monitor.Y, MonW = monitor.Width, MonH = monitor.Height,
            WorkX = work.X, WorkY = work.Y, WorkW = work.Width, WorkH = work.Height,
            Scale = scale, Mode = (int)mode, CatMood = HasCat ? -2 : -1, Muted = Muted ? 1 : 0, RealRun = real ? 1 : 0,
            LabelOffset = labelOffset, Panel = panel.Handle,
            Entries = Pin(native), Count = native.Length,
            Wall = Pin(wall.Px), WallW = wall.W, WallH = wall.H,
            Icons = Pin(iconData), IconW = icons.Length > 0 ? icons[0].W : 0, IconH = icons.Length > 0 ? icons[0].H : 0,
            Labels = Pin(labelData), LabelW = labels.Length > 0 ? labels[0].W : 0, LabelH = labels.Length > 0 ? labels[0].H : 0,
            Logo = Pin(logo.Px), LogoW = logo.W, LogoH = logo.H,
        };
        int ok;
        try { ok = Native.rd_start(ref start); }
        finally { foreach (var h in handles) h.Free(); }
        if (ok == 0)
        {
            WindowHider.Restore();
            Note = L.T("Couldn't start: Direct3D 11 isn't available on this computer.");
            Stage = Stage.Ready;
            Changed();
            return;
        }
        running = true;
        Stage = Stage.Running;
        Phase = Phase.Dropping;
        Status = "Warming up";
        uiTimer.Start();
        Changed();
        panel.Activate();
    }

    static uint[] Concat(Pixels[] list)
    {
        if (list.Length == 0) return Array.Empty<uint>();
        int each = list[0].Px.Length;
        var all = new uint[each * list.Length];
        for (int i = 0; i < list.Length; i++) Array.Copy(list[i].Px, 0, all, i * each, Math.Min(each, list[i].Px.Length));
        return all;
    }

    void SyncUI()
    {
        if (!running || Native.rd_get_state(out var s) == 0) return;
        bool structural = false;
        string status = Native.StatusText(s);
        var phase = (Phase)s.Phase;
        if (phase != Phase) { Phase = phase; structural = true; }
        if (s.Discarded >= 0 && Outcome != (CleanMode)s.Discarded) { Outcome = (CleanMode)s.Discarded; structural = true; }
        if ((s.Paused != 0) != Paused) { Paused = s.Paused != 0; structural = true; }
        Status = status;
        Battery = s.Battery; Bin = s.Bin; Collected = s.Collected; CollectedBytes = s.CollectedBytes; RunTime = s.RunTime;
        // Skip-the-question path.
        if (Phase == Phase.Done && !actionStarted && SkipFinalClick && Mode != CleanMode.Tidy && countdown == null)
        {
            if (Mode == CleanMode.Trash) Perform(CleanMode.Trash); else StartDeleteCountdown();
            structural = true;
        }
        if (Phase == Phase.Tidied && RealRun && !actionStarted) { actionStarted = true; ApplyTidy(); structural = true; }
        if (s.Finished != 0) { FinishRun(); return; }
        panel.Sync(structural);
    }

    public void TogglePause() { if (running && !Applying) Native.rd_toggle_pause(); }
    public void PutBack() { if (running) Native.rd_put_back(); }
    public void SetMuted(bool m) { Muted = m; Native.rd_set_muted(m ? 1 : 0); Changed(); }

    public void CancelCountdown()
    {
        countdown?.Stop(); countdown = null;
        DeleteCountdown = null;
        actionStarted = true;
        Native.rd_put_back();
        Changed();
    }

    // MARK: - Real actions

    /// Permanent, so even with the question skipped there's a moment to change your mind.
    void StartDeleteCountdown()
    {
        DeleteCountdown = 10;
        countdown = new System.Windows.Forms.Timer { Interval = 1000 };
        countdown.Tick += (_, _) =>
        {
            DeleteCountdown--;
            if (DeleteCountdown <= 0)
            {
                countdown?.Stop(); countdown = null; DeleteCountdown = null;
                Perform(CleanMode.Delete);
            }
            Changed();
        };
        countdown.Start();
    }

    public void Choose(CleanMode choice) => Perform(choice);

    async void Perform(CleanMode choice)
    {
        if (!running || actionStarted || Phase != Phase.Done || choice == CleanMode.Tidy) return;
        actionStarted = true;
        Outcome = choice;
        Native.rd_discard((int)choice);
        Changed();
        if (!RealRun) return;

        var states = ItemStates();
        var excluded = new HashSet<int>(Excluded);
        var targets = new List<FileOps.Target>();
        for (int i = 0; i < states.Length && i < entries.Count; i++)
        {
            var e = entries[i];
            if (states[i].InDock == 0 || states[i].IsProtected != 0 || excluded.Contains(i) || e.Path == null) continue;
            targets.Add(new FileOps.Target(i, e.Path, e.Modified, new PointF(states[i].HomeX, states[i].HomeY)));
        }
        Applying = true;
        Changed();
        var watch = Stopwatch.StartNew();
        var o = await Task.Run(() => FileOps.Delete(targets, choice == CleanMode.Trash));
        Report(choice, o, excluded.Count);
        var failed = new HashSet<int>(o.Failed.Select(f => f.index));
        var back = Enumerable.Range(0, states.Length).Where(i => states[i].InDock != 0 && (failed.Contains(i) || excluded.Contains(i))).ToArray();
        // Let the bag finish draining, and give Explorer time to redraw beneath the overlay.
        int wait = (int)(Math.Max(0, 1500 - watch.ElapsedMilliseconds) + 700);
        await Task.Delay(wait);
        Applying = false;
        if (running) Native.rd_finish_after_action(back, back.Length);
        Changed();
    }

    Native.ItemState[] ItemStates()
    {
        var a = new Native.ItemState[entries.Count];
        int n = Native.rd_get_items(a, a.Length);
        return n == a.Length ? a : a.Take(n).ToArray();
    }

    void Report(CleanMode choice, FileOps.Outcome o, int excludedCount)
    {
        int n = o.Done.Count;
        string title = choice == CleanMode.Delete
            ? L.Items(n, "Permanently deleted {0} item", "Permanently deleted {0} items")
            : L.Items(n, "Moved {0} item to the Recycle Bin", "Moved {0} items to the Recycle Bin");
        var notes = new List<string>();
        if (o.Failed.Count > 0) notes.Add(L.F(choice == CleanMode.Delete ? "{0} couldn't be deleted and stayed on your desktop." : "{0} couldn't be moved and stayed on your desktop.", o.Failed.Count));
        if (excludedCount > 0) notes.Add(L.F("{0} kept, as you chose.", excludedCount));
        if (LeftAlone > 0) notes.Add(L.F("{0} left alone for safety.", LeftAlone));
        if (n == 0) title = L.T("Nothing was changed");
        var recycled = o.Recycled;
        var lay = layout; var mon = monitor; float sc = scale;
        if (choice == CleanMode.Trash && recycled.Count > 0)
        {
            undoAction = async () =>
            {
                Result = new RunResult(L.T("Bringing items back…"));
                Changed();
                int count = await Task.Run(() =>
                {
                    int c = FileOps.Restore(recycled);
                    // Explorer needs a moment to list them before they can be placed.
                    Thread.Sleep(900);
                    var back = recycled.Where(r => File.Exists(r.Original) || Directory.Exists(r.Original)).Select(r => (r.Original, r.Position)).ToList();
                    FileOps.SetPositions(back, lay, mon, sc);
                    return c;
                });
                string? detail = count < recycled.Count ? L.F("{0} are still in the Recycle Bin.", recycled.Count - count) : null;
                Result = new RunResult(L.Items(count, "Brought back {0} item", "Brought back {0} items"), detail);
                Changed();
            };
        }
        Result = new RunResult(title, notes.Count == 0 ? null : string.Join(" ", notes), undoAction != null, n == 0 && o.Failed.Count > 0);
    }

    public void Undo() { var a = undoAction; undoAction = null; a?.Invoke(); }
    public void DismissResult() { Result = null; undoAction = null; Changed(); }

    public void SupportClicked(string? url)
    {
        if (url != null)
        {
            try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); } catch { }
            Support = SupportCard.Thanked;
            settings.SupportDone = true;
            settings.Save();
        }
        else Support = SupportCard.Hidden;
        Changed();
    }

    async void ApplyTidy()
    {
        Applying = true;
        Changed();
        var states = ItemStates();
        var moves = new List<(string, PointF)>();
        var old = new List<(string, PointF)>();
        for (int i = 0; i < states.Length && i < entries.Count; i++)
        {
            if (states[i].IsProtected != 0 || entries[i].Path is not { } p) continue;
            moves.Add((p, new PointF(states[i].RestX, states[i].RestY)));
            old.Add((p, new PointF(states[i].HomeX, states[i].HomeY)));
        }
        var lay = layout; var mon = monitor; float sc = scale;
        int flags = await Task.Run(Native.rd_desktop_flags);
        bool free = flags >= 0 && (flags & 0x1) == 0;
        int placed = free ? await Task.Run(() => FileOps.SetPositions(moves, lay, mon, sc)) : 0;
        Applying = false;
        if (!free)
            Result = new RunResult(L.T("Your desktop wasn't sorted"), L.T("Windows is arranging your icons automatically. To use Tidy up, right-click the desktop, open View and turn off Auto arrange icons."), IsError: true);
        else if (placed < moves.Count)
            Result = new RunResult(L.T("Tidy up didn't finish"), L.T("Explorer didn't accept every move. No files were changed."), IsError: true);
        else
        {
            undoAction = async () =>
            {
                Result = new RunResult(L.T("Putting icons back…"));
                Changed();
                await Task.Run(() => FileOps.SetPositions(old, lay, mon, sc));
                Result = new RunResult(L.T("Icons are back where they were"));
                Changed();
            };
            string snap = (flags & 0x4) != 0 ? L.T(" Align icons to grid is on, so Windows may nudge them onto its grid.") : "";
            Result = new RunResult(L.Items(moves.Count, "Sorted {0} item into columns", "Sorted {0} items into columns"), L.T("Only the icons moved. Your files are exactly where they were.") + snap, CanUndo: true);
            FileOps.AppendLog($"tidy: arranged {moves.Count} icons");
        }
        Changed();
        await Task.Delay(500);
        if (running) Native.rd_finish_after_action(Array.Empty<int>(), 0);
    }

    /// The overlay has faded to reveal the real desktop, which now matches it.
    void FinishRun()
    {
        Teardown();
        Stage = Stage.Ready;
        OfferSupport();
        Changed();
        ShowPanel();
    }

    /// After the first clean that finished properly, then after every fifth, until someone stars the repo or buys a coffee.
    /// "No thanks" only closes it for now. Nothing leaves the computer.
    void OfferSupport()
    {
        if (settings.SupportDone || Result?.IsError == true) return;
        settings.FinishedCleans++;
        settings.Save();
        if (settings.FinishedCleans == 1 || settings.FinishedCleans % 5 == 0) Support = SupportCard.Asking;
    }

    public void StopAndRestore()
    {
        countdown?.Stop(); countdown = null;
        DeleteCountdown = null;
        Teardown();
        Stage = Stage.Ready;
        Changed();
    }

    /// Removing the overlay is the whole restore: the real desktop was never changed.
    void Teardown()
    {
        uiTimer.Stop();
        if (running) Native.rd_stop();
        running = false;
        Applying = false;
        foreach (var e in entries) e.SampleImage?.Dispose();
        entries = new();
        WindowHider.Restore();
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing) { Teardown(); tray.Dispose(); uiTimer.Dispose(); }
        base.Dispose(disposing);
    }
}
