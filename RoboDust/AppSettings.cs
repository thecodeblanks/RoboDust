using System.Text.Json;

namespace RoboDust;

/// Remembered between launches, like the UserDefaults in the macOS app.
internal sealed class AppSettings
{
    public int Mode { get; set; } = (int)CleanMode.Trash;
    public bool HasCat { get; set; }
    /// Off by default: Recycle Bin and Delete wait for one final click once everything is collected.
    public bool SkipFinalClick { get; set; }
    /// Cleans that finished properly. The support card shows after the first, then after every fifth.
    public int FinishedCleans { get; set; }
    /// Set once someone stars the repo or buys a coffee: the card never shows again.
    public bool SupportDone { get; set; }
    /// "" follows the Windows display language; "en" or "tr" picks one.
    public string Language { get; set; } = "";

    public static string DataDir { get; } =
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "RoboDust");

    static string FilePath => Path.Combine(DataDir, "settings.json");

    public static AppSettings Load()
    {
        try
        {
            if (File.Exists(FilePath) && JsonSerializer.Deserialize<AppSettings>(File.ReadAllText(FilePath)) is { } s)
            {
                if (s.Mode < 0 || s.Mode > 2) s.Mode = (int)CleanMode.Trash;
                return s;
            }
        }
        catch { }
        return new AppSettings();
    }

    public void Save()
    {
        try
        {
            Directory.CreateDirectory(DataDir);
            File.WriteAllText(FilePath, JsonSerializer.Serialize(this, new JsonSerializerOptions { WriteIndented = true }));
        }
        catch { }
    }
}
