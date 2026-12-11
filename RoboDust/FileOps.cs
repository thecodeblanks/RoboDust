using System.Drawing;

namespace RoboDust;

/// The only code that acts on real files. Every item is checked again right before it is touched.
/// A port of FileOps.swift from RoboDust for macOS by Raufan.
internal static class FileOps
{
    public sealed record Target(int Index, string Path, DateTime? Modified, PointF Position);
    public sealed record Recycled(string Original, string InBin, PointF Position);

    public sealed class Outcome
    {
        public List<int> Done = new();
        public List<(int index, string reason)> Failed = new();
        public List<Recycled> Recycled = new();
    }

    public static string HistoryPath => Path.Combine(AppSettings.DataDir, "history.log");

    /// null means safe to act on. Never follows links: acts on the link itself, not what it points to.
    public static string? Refusal(Target t)
    {
        string name = Path.GetFileName(t.Path.TrimEnd('\\'));
        if (string.IsNullOrEmpty(name) || name == "." || name == "..") return "Unsafe name";
        string? parent = Path.GetDirectoryName(t.Path.TrimEnd('\\'));
        if (!string.Equals(parent?.TrimEnd('\\'), Desk.DesktopFolder.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase)) return "Not directly on the desktop";
        FileSystemInfo fi = Directory.Exists(t.Path) ? new DirectoryInfo(t.Path) : new FileInfo(t.Path);
        if (!fi.Exists) return "No longer there";
        if (t.Modified is { } then && Math.Abs((fi.LastWriteTimeUtc - then).TotalSeconds) > 1) return "Changed during the clean";
        return null;
    }

    static bool Exists(string p) => File.Exists(p) || Directory.Exists(p);

    public static Outcome Delete(IReadOnlyList<Target> targets, bool recycle)
    {
        var o = new Outcome();
        foreach (var t in targets)
        {
            if (Refusal(t) is { } why) { o.Failed.Add((t.Index, why)); continue; }
            string inBin = "";
            int hr = 0;
            Native.DeleteCallback cb = (_, h, where) => { hr = h; inBin = where ?? ""; };
            int ok = Native.rd_delete_item(t.Index, t.Path, recycle ? 1 : 0, cb);
            GC.KeepAlive(cb);
            // The filesystem decides what happened, not the operation's own report.
            if (!Exists(t.Path))
            {
                o.Done.Add(t.Index);
                if (recycle && inBin.Length > 0) o.Recycled.Add(new Recycled(t.Path, inBin, t.Position));
            }
            else o.Failed.Add((t.Index, ok != 0 ? "Windows kept it" : hr != 0 ? $"Windows refused (0x{hr:X8})" : "Windows refused"));
        }
        Log(recycle ? "recycle" : "delete", o, targets);
        return o;
    }

    /// Moves recycled items back to where they were, under their original names.
    public static int Restore(IReadOnlyList<Recycled> items)
    {
        int count = 0;
        foreach (var r in items)
        {
            if (Exists(r.Original)) continue;
            string folder = Path.GetDirectoryName(r.Original) ?? Desk.DesktopFolder;
            Native.rd_restore_item(r.InBin, folder, Path.GetFileName(r.Original));
            if (Exists(r.Original)) count++;
        }
        AppendLog($"undo recycle: restored {count} of {items.Count}");
        return count;
    }

    /// Tidy up changes where icons sit, never where files live. Positions are icon centres in
    /// monitor points; Explorer wants the icon's top-left in its list view's coordinates.
    public static int SetPositions(IReadOnlyList<(string path, PointF center)> moves, DeskLayout layout, Rectangle monitor, float scale)
    {
        if (moves.Count == 0) return 0;
        string[] paths = moves.Select(m => m.path).ToArray();
        int[] xy = new int[moves.Count * 2];
        for (int i = 0; i < moves.Count; i++)
        {
            float sx = monitor.Left + moves[i].center.X * scale, sy = monitor.Top + moves[i].center.Y * scale;
            xy[i * 2] = (int)MathF.Round(sx - layout.Origin.X - layout.IconPx / 2f);
            xy[i * 2 + 1] = (int)MathF.Round(sy - layout.Origin.Y - 5 - layout.IconPx / 2f);
        }
        // Explorer nudges an icon aside when its new spot is still taken by one that hasn't moved yet.
        // A second pass, once every spot has been vacated, puts those exactly where they belong.
        int placed = Native.rd_desktop_set_positions(paths, xy, moves.Count);
        if (placed > 0) Native.rd_desktop_set_positions(paths, xy, moves.Count);
        return placed;
    }

    static void Log(string action, Outcome o, IReadOnlyList<Target> targets)
    {
        var byIndex = targets.ToDictionary(t => t.Index, t => t.Path);
        var lines = new List<string> { $"{action}: {o.Done.Count} done, {o.Failed.Count} left alone" };
        lines.AddRange(o.Done.Where(byIndex.ContainsKey).Select(i => $"  done {byIndex[i]}"));
        lines.AddRange(o.Failed.Where(f => byIndex.ContainsKey(f.index)).Select(f => $"  left {byIndex[f.index]} ({f.reason})"));
        AppendLog(string.Join("\n", lines));
    }

    public static void AppendLog(string text)
    {
        try
        {
            Directory.CreateDirectory(AppSettings.DataDir);
            File.AppendAllText(HistoryPath, $"[{DateTime.Now:yyyy-MM-ddTHH:mm:sszzz}] {text}\n");
        }
        catch { }
    }
}

/// "Clear my windows so I can watch": minimizes what's open, and puts it all back afterwards.
internal static class WindowHider
{
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr p);
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr h, int cmd);
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern IntPtr GetWindowLongPtrW(IntPtr h, int i);
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [System.Runtime.InteropServices.DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int attr, out int v, int size);
    delegate bool EnumProc(IntPtr h, IntPtr p);

    static readonly List<IntPtr> hidden = new();

    public static void Hide()
    {
        uint me = (uint)Environment.ProcessId;
        var found = new List<IntPtr>();
        EnumWindows((h, _) =>
        {
            if (!IsWindowVisible(h) || IsIconic(h)) return true;
            long style = GetWindowLongPtrW(h, -16).ToInt64(), ex = GetWindowLongPtrW(h, -20).ToInt64();
            if ((style & 0x00020000) == 0 || (ex & 0x80) != 0) return true;       // WS_MINIMIZEBOX, WS_EX_TOOLWINDOW
            if (GetWindow(h, 4) != IntPtr.Zero) return true;                        // owned windows go with their owner
            GetWindowThreadProcessId(h, out uint pid);
            if (pid == me) return true;
            if (DwmGetWindowAttribute(h, 14, out int cloaked, 4) == 0 && cloaked != 0) return true;
            found.Add(h);
            return true;
        }, IntPtr.Zero);
        foreach (var h in found) ShowWindowAsync(h, 7);                           // SW_SHOWMINNOACTIVE
        hidden.AddRange(found);
    }

    public static void Restore()
    {
        // Restored bottom to top, so the window that was in front ends up in front again.
        // SW_RESTORE brings a maximized window back maximized.
        for (int i = hidden.Count - 1; i >= 0; i--) ShowWindowAsync(hidden[i], 9);
        hidden.Clear();
    }
}
