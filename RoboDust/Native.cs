using System.Runtime.InteropServices;

namespace RoboDust;

// Mirrors robodust_native/api.h. Field order and types must match it exactly.
internal static class Native
{
    private const string Dll = "robodust_native.dll";

    [StructLayout(LayoutKind.Sequential)]
    public struct Entry
    {
        public float Cx, Cy;
        public long Bytes;
        public int Kind;
        public int IsProtected;
        public float R, G, B;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct Start
    {
        public int MonX, MonY, MonW, MonH;
        public int WorkX, WorkY, WorkW, WorkH;
        public float Scale;
        public int Mode;
        public int CatMood;
        public int Muted;
        public int RealRun;
        public float LabelOffset;
        public IntPtr Panel;
        public IntPtr Entries; public int Count;
        public IntPtr Wall; public int WallW, WallH;
        public IntPtr Icons; public int IconW, IconH;
        public IntPtr Labels; public int LabelW, LabelH;
        public IntPtr Logo; public int LogoW, LogoH;
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct State
    {
        public int Phase;
        public int Paused;
        public int Discarded;
        public int DoneFired;
        public int Finished;
        public int ItemCount;
        public float Battery, Bin;
        public int Collected;
        public int BinCount;
        public long CollectedBytes;
        public float RunTime;
        public int Mode;
        public fixed byte Status[128];
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct ItemState
    {
        public int InDock, IsProtected;
        public float HomeX, HomeY, RestX, RestY;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct Map
    {
        public float W, H, R;
        public float RobotX, RobotY, Heading;
        public float DockX, DockY;
        public int TrailCount, ItemCount;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MapItem { public float X, Y; public int Kind; }

    [UnmanagedFunctionPointer(CallingConvention.StdCall, CharSet = CharSet.Unicode)]
    public delegate void DesktopItemCallback(string path, string name, int x, int y);

    [UnmanagedFunctionPointer(CallingConvention.StdCall, CharSet = CharSet.Unicode)]
    public delegate void DeleteCallback(int index, int hr, string recycledPath);

    [DllImport(Dll)] public static extern int rd_start(ref Start start);
    [DllImport(Dll)] public static extern void rd_stop();
    [DllImport(Dll)] public static extern void rd_set_meow(int which, short[] pcm, int count);
    [DllImport(Dll)] public static extern void rd_set_muted(int muted);
    [DllImport(Dll)] public static extern void rd_toggle_pause();
    [DllImport(Dll)] public static extern void rd_put_back();
    [DllImport(Dll)] public static extern void rd_discard(int mode);
    [DllImport(Dll)] public static extern void rd_send_home();
    [DllImport(Dll)] public static extern void rd_finish_after_action(int[] idx, int n);
    [DllImport(Dll)] public static extern int rd_get_state(out State state);
    [DllImport(Dll)] public static extern int rd_get_items([Out] ItemState[] items, int cap);
    [DllImport(Dll)] public static extern int rd_get_map(out Map map, [Out] float[] trail, int trailCap, [Out] MapItem[] items, int itemCap);

    [DllImport(Dll)] public static extern int rd_desktop_read(DesktopItemCallback cb, [Out] int[] info);
    [DllImport(Dll)] public static extern int rd_desktop_flags();
    [DllImport(Dll, CharSet = CharSet.Unicode)] public static extern int rd_desktop_set_positions(string[] paths, int[] xy, int n);
    [DllImport(Dll, CharSet = CharSet.Unicode)] public static extern int rd_shell_image(string path, int size, int iconOnly, [Out] uint[] px, int cap, out int w, out int h);
    [DllImport(Dll, CharSet = CharSet.Unicode)] public static extern int rd_type_icon(string name, int isFolder, int size, [Out] uint[] px);
    [DllImport(Dll, CharSet = CharSet.Unicode)] public static extern int rd_delete_item(int index, string path, int recycle, DeleteCallback cb);
    [DllImport(Dll, CharSet = CharSet.Unicode)] public static extern int rd_restore_item(string recycledPath, string folder, string name);

    public static unsafe string StatusText(State s)
    {
        byte* p = s.Status;
        int n = 0;
        while (n < 128 && p[n] != 0) n++;
        return System.Text.Encoding.UTF8.GetString(p, n);
    }
}
