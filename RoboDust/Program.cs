using System.Runtime.InteropServices;

// Windows APIs come only from System32, so a DLL dropped next to RoboDust.exe (often the Downloads folder) is never loaded.
[assembly: DefaultDllImportSearchPaths(DllImportSearchPath.System32)]

namespace RoboDust;

internal static class Program
{
    const string SingleInstanceName = @"Local\RoboDust.SingleInstance";
    const string ShowPanelName = @"Local\RoboDust.ShowPanel";

    [STAThread]
    static void Main(string[] args)
    {
        // robodust_native.dll is loaded by its full path in the app folder and nowhere else.
        NativeLibrary.SetDllImportResolver(typeof(Program).Assembly, (name, _, _) =>
            name == "robodust_native.dll" ? NativeLibrary.Load(Path.Combine(AppContext.BaseDirectory, name)) : IntPtr.Zero);

        using var mutex = new Mutex(true, SingleInstanceName, out bool first);
        using var showPanel = new EventWaitHandle(false, EventResetMode.AutoReset, ShowPanelName);
        if (!first)
        {
            showPanel.Set();
            return;
        }

        Application.SetHighDpiMode(HighDpiMode.SystemAware);
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);

        // --demo starts the sample mess straight away, for trying it out and for testing. --cat brings the cat along.
        var app = new AppController(AppSettings.Load(), args.Contains("--demo"), args.Contains("--cat"));
        new Thread(() =>
        {
            while (true)
            {
                showPanel.WaitOne();
                app.ShowPanelFromAnyThread();
            }
        }) { IsBackground = true, Name = "RoboDust show panel" }.Start();

        Application.Run(app);
    }
}
