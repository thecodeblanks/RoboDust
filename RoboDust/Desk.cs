using System.Drawing;

namespace RoboDust;

// Matches Kind in robodust_native/sim.h; the order is the order Tidy up sorts by.
internal enum Kind { Folder, Image, Video, Document, Archive, Audio, Other }

internal enum CleanMode { Tidy = 0, Trash = 1, Delete = 2 }

/// One thing on the desktop, as far as drawing is concerned. A port of DesktopEntry in Items.swift.
internal sealed class DeskEntry
{
    public string Name = "";
    public string? Path;                 // null for sample items
    public PointF Center;                // icon centre, points, relative to the monitor's top-left
    public long Bytes;
    public Kind Kind;
    public bool IsFolder;
    public DateTime? Modified;
    public string? ProtectedReason;      // Trash and Delete leave these alone
    public bool Missing;                 // shown on the desktop but not a file there, such as This PC
    public Bitmap? SampleImage;          // sample items carry their picture
}

internal sealed class DeskLayout
{
    public int IconPx = 48;              // the desktop's icon size in pixels
    public int SpacingX = 75, SpacingY = 75;
    public Point Origin;                 // the icon list view's top-left, screen pixels
    public int Flags;                    // Explorer's folder flags
    public bool AutoArrange => (Flags & 0x1) != 0;
    public bool SnapToGrid => (Flags & 0x4) != 0;
}

internal static class Desk
{
    public static string DesktopFolder => Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);

    public static bool DesktopIsOneDrive
    {
        get
        {
            string d = DesktopFolder;
            foreach (var v in new[] { "OneDrive", "OneDriveConsumer", "OneDriveCommercial" })
            {
                string? root = Environment.GetEnvironmentVariable(v);
                if (!string.IsNullOrEmpty(root) && d.StartsWith(root.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) return true;
            }
            return false;
        }
    }

    public static Kind KindOf(string name, bool isFolder)
    {
        if (isFolder) return Kind.Folder;
        string ext = System.IO.Path.GetExtension(name).ToLowerInvariant();
        return ext switch
        {
            ".png" or ".jpg" or ".jpeg" or ".gif" or ".bmp" or ".webp" or ".heic" or ".heif" or ".tif" or ".tiff" or ".svg" or ".ico" or ".raw" or ".psd" => Kind.Image,
            ".mp4" or ".mov" or ".mkv" or ".avi" or ".wmv" or ".webm" or ".m4v" or ".flv" => Kind.Video,
            ".mp3" or ".wav" or ".m4a" or ".flac" or ".aac" or ".ogg" or ".wma" or ".opus" => Kind.Audio,
            ".zip" or ".rar" or ".7z" or ".tar" or ".gz" or ".bz2" or ".xz" or ".iso" or ".cab" => Kind.Archive,
            ".pdf" or ".txt" or ".md" or ".rtf" or ".doc" or ".docx" or ".odt" or ".xls" or ".xlsx" or ".ods" or ".csv"
                or ".ppt" or ".pptx" or ".odp" or ".pages" or ".numbers" or ".key" or ".log" or ".json" or ".xml" or ".html" or ".htm" => Kind.Document,
            _ => Kind.Other,
        };
    }

    /// Read-only: asks Explorer for the desktop's items and where they sit.
    public static List<DeskEntry>? Read(Rectangle monitor, float scale, out DeskLayout layout)
    {
        var raw = new List<(string path, string name, int x, int y)>();
        int[] info = new int[6];
        Native.DesktopItemCallback cb = (p, n, x, y) => raw.Add((p, n, x, y));
        int count = Native.rd_desktop_read(cb, info);
        GC.KeepAlive(cb);
        layout = new DeskLayout();
        if (count < 0) return null;
        layout.SpacingX = info[0]; layout.SpacingY = info[1];
        layout.IconPx = (int)Math.Round(info[2] * scale);
        layout.Origin = new Point(info[3], info[4]);
        layout.Flags = info[5];

        string desktop = DesktopFolder;
        var result = new List<DeskEntry>();
        foreach (var (path, name, x, y) in raw)
        {
            float sx = layout.Origin.X + x + layout.IconPx / 2f;
            float sy = layout.Origin.Y + y + 5 + layout.IconPx / 2f;
            if (sx < monitor.Left || sy < monitor.Top || sx > monitor.Right || sy > monitor.Bottom) continue;
            var c = new PointF((sx - monitor.Left) / scale, (sy - monitor.Top) / scale);
            result.Add(Entry(path, name, c, desktop));
        }
        return result;
    }

    static DeskEntry Entry(string path, string name, PointF center, string desktop)
    {
        var e = new DeskEntry { Name = name, Path = path, Center = center };
        bool isPath = path.Length > 2 && (path[1] == ':' || path.StartsWith(@"\\")) && !path.StartsWith("::");
        FileSystemInfo? fi = null;
        if (isPath)
        {
            if (Directory.Exists(path)) fi = new DirectoryInfo(path);
            else if (File.Exists(path)) fi = new FileInfo(path);
        }
        if (fi == null)
        {
            // This PC, the Recycle Bin and the like appear on the desktop without being files there.
            e.Missing = true;
            e.Kind = Kind.Other;
            e.Bytes = 200_000;
            e.ProtectedReason = "Not a file on the desktop";
            return e;
        }
        e.IsFolder = fi is DirectoryInfo;
        e.Kind = KindOf(path, e.IsFolder);
        e.Bytes = fi is FileInfo f ? f.Length : 40_000_000;
        e.Modified = fi.LastWriteTimeUtc;
        string ext = System.IO.Path.GetExtension(path).ToLowerInvariant();
        string? parent = System.IO.Path.GetDirectoryName(path.TrimEnd('\\'));
        if (!string.Equals(parent?.TrimEnd('\\'), desktop.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase))
            e.ProtectedReason = "Shared with other users";
        else if ((fi.Attributes & (FileAttributes.ReadOnly | FileAttributes.System)) != 0 && !e.IsFolder)
            e.ProtectedReason = "Locked";
        else if ((fi.Attributes & FileAttributes.System) != 0)
            e.ProtectedReason = "Locked";
        else if (DateTime.UtcNow - fi.LastWriteTimeUtc < TimeSpan.FromMinutes(10))
            e.ProtectedReason = "Changed in the last 10 minutes";
        else if (e.IsFolder && Directory.Exists(System.IO.Path.Combine(path, ".git")))
            e.ProtectedReason = "Code project";
        else if (ext is ".lnk" or ".url" or ".exe" or ".appref-ms")
            e.ProtectedReason = "App";
        return e;
    }

    struct SeededRng
    {
        ulong s;
        public SeededRng(ulong seed) { s = unchecked(seed * 0x9E3779B97F4A7C15UL) | 1; }
        public ulong Next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
        public float Unit() => (Next() >> 40) / (float)(1UL << 24);
        public float R(float a, float b) => a + (b - a) * Unit();
    }

    /// A believable mess that contains nothing of the user's. Same code path after this point.
    public static List<DeskEntry> Sample(SizeF size)
    {
        var rng = new SeededRng(20261101);
        float W = size.Width, H = size.Height;
        (string, Kind, long)[] specs =
        {
            ("final-final-v2.pdf", Kind.Document, 2_400_000), ("meeting-that-could-be-an-email.txt", Kind.Document, 3_000),
            ("Screenshot 2026-10-12 091422.png", Kind.Image, 900_000), ("Screenshot 2026-10-12 091431.png", Kind.Image, 880_000),
            ("Screenshot 2026-10-14 170211.png", Kind.Image, 1_400_000), ("Screenshot 2026-10-19 114708.png", Kind.Image, 760_000),
            ("Screenshot 2026-10-21 223051.png", Kind.Image, 1_100_000), ("Screenshot 2026-10-28 080540.png", Kind.Image, 650_000),
            ("Screen Recording 2026-10-30 145030.mp4", Kind.Video, 4_200_000_000), ("weekend-take-12.mov", Kind.Video, 2_100_000_000),
            ("demo-for-nobody.mp4", Kind.Video, 880_000_000), ("backup-of-the-backup.zip", Kind.Archive, 6_300_000_000),
            ("old-site.zip", Kind.Archive, 310_000_000), ("taxes-2023.zip", Kind.Archive, 44_000_000),
            ("budget-snacks.xlsx", Kind.Document, 90_000), ("q3-slides-actually-final.pptx", Kind.Document, 38_000_000),
            ("do-not-delete", Kind.Folder, 900_000_000), ("to-delete-later", Kind.Folder, 120_000_000), ("desktop-cleaning", Kind.Folder, 40_000_000),
            ("icons", Kind.Folder, 15_000_000), ("misc", Kind.Folder, 80_000_000), ("misc 2", Kind.Folder, 60_000_000), ("New folder", Kind.Folder, 0),
            ("three-dollar-song.m4a", Kind.Audio, 7_000_000), ("voice-memo-idea.m4a", Kind.Audio, 3_000_000),
            ("IMG_2041.jpeg", Kind.Image, 3_800_000), ("IMG_2042.jpeg", Kind.Image, 3_600_000), ("IMG_2043.jpeg", Kind.Image, 4_100_000),
            ("blurry-pigeon.heic", Kind.Image, 2_200_000), ("coffee-receipt.jpg", Kind.Image, 400_000), ("logo-new-NEW.png", Kind.Image, 300_000),
            ("logo-old.png", Kind.Image, 220_000), ("notes.txt", Kind.Document, 1_000), ("notes - Copy.txt", Kind.Document, 1_000),
            ("notes - Copy (2).txt", Kind.Document, 1_000), ("invoice-sample.pdf", Kind.Document, 120_000), ("resume_v14.pdf", Kind.Document, 210_000),
            ("ergonomic-chair.pdf", Kind.Document, 3_100_000), ("New Text Document.txt", Kind.Document, 12), ("New Text Document (2).txt", Kind.Document, 40),
            ("wallpaper-idea.png", Kind.Image, 5_400_000), ("mood-board.png", Kind.Image, 8_100_000),
        };
        var outList = new List<DeskEntry>();
        // A tidy column on the left like Explorer's, a dense pile in the middle, stragglers everywhere else.
        for (int i = 0; i < specs.Length; i++)
        {
            var (name, kind, bytes) = specs[i];
            float x, y;
            int bucket = i % 5;
            if (bucket == 0)
            {
                float col = (i / 5) / 6, row = (i / 5) % 6;
                x = 58 + col * 110; y = 90 + row * 104;
            }
            else if (bucket == 4)
            {
                x = rng.R(120, W - 120); y = rng.R(110, H - 300);
            }
            else
            {
                float a = rng.R(0, 6.283f), d = rng.R(0.25f, 1) * rng.R(170, 420);
                x = W * 0.52f + MathF.Cos(a) * d * 1.5f; y = H * 0.42f + MathF.Sin(a) * d;
            }
            x = Math.Clamp(x, 60, W - 60); y = Math.Clamp(y, 70, H - 170);
            outList.Add(new DeskEntry
            {
                Name = name, Center = new PointF(x, y), Bytes = bytes, Kind = kind, IsFolder = kind == Kind.Folder,
                SampleImage = kind == Kind.Image ? Sprites.SampleThumbnail(i, name.StartsWith("Screenshot")) : null,
            });
        }
        return outList;
    }
}
