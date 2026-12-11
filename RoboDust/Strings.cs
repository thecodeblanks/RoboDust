using System.Globalization;

namespace RoboDust;

/// English and Turkish. Every English text the user sees is a key here; Turkish is looked up from it.
/// The native side writes its status lines in English, and they are translated here too.
internal static class L
{
    public static bool Tr { get; private set; }

    /// language: "" follows Windows, "en" or "tr" picks one.
    public static void Set(string? language)
    {
        Tr = language switch
        {
            "tr" => true,
            "en" => false,
            _ => CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "tr",
        };
    }

    public static string T(string en)
    {
        if (!Tr) return en;
        if (Map.TryGetValue(en, out var tr)) return tr;
        const string preview = " (preview)";
        if (en.EndsWith(preview) && Map.TryGetValue(en[..^preview.Length], out var head)) return head + " (önizleme)";
        return en;
    }

    public static string F(string en, params object[] args) => string.Format(T(en), args);

    /// English picks "item" or "items"; Turkish keeps the noun singular after a number.
    public static string Items(int n, string one, string many) => F(n == 1 ? one : many, n);

    static readonly Dictionary<string, string> Map = new()
    {
        // Robot and cat, from the native side.
        ["Warming up"] = "Isınıyor",
        ["Paused"] = "Duraklatıldı",
        ["Setting down"] = "Yere iniyor",
        ["Back to work"] = "İşe dönüyor",
        ["Leaving the dock"] = "İstasyondan çıkıyor",
        ["Mapping your desktop"] = "Masaüstünün haritası çıkarılıyor",
        ["Big file. Straining…"] = "Büyük dosya. Zorlanıyor…",
        ["Cleaning"] = "Temizliyor",
        ["Picking up stragglers"] = "Kalanları topluyor",
        ["Heading home"] = "Eve dönüyor",
        ["Bin full, heading to the dock"] = "Hazne doldu, istasyona gidiyor",
        ["Reversing onto the dock"] = "Geri geri istasyona giriyor",
        ["Self-emptying"] = "Kendini boşaltıyor",
        ["All clean"] = "Tertemiz",
        ["Sorting into columns"] = "Sütunlara diziyor",
        ["Tidy-up preview"] = "Toparlama önizlemesi",
        ["Putting everything back"] = "Her şeyi geri koyuyor",
        ["Everything's back"] = "Her şey yerinde",
        ["Put me down!"] = "İndir beni!",
        ["Moved to the Recycle Bin"] = "Geri Dönüşüm Kutusu'na taşındı",
        ["Deleted"] = "Silindi",
        ["Under attack"] = "Saldırı altında",
        ["The cat knocked a file away"] = "Kedi bir dosyayı fırlattı",
        ["The cat ran off to hide"] = "Kedi saklanmaya kaçtı",
        ["There's a cat in the way"] = "Yolda bir kedi var",
        ["Mapping"] = "Haritalanıyor",

        // Tray and About.
        ["About RoboDust"] = "RoboDust hakkında",
        ["Show RoboDust"] = "RoboDust'ı göster",
        ["Stop and restore desktop"] = "Durdur ve masaüstünü geri getir",
        ["Language"] = "Dil",
        ["Same as Windows"] = "Windows ile aynı",
        ["Quit"] = "Çık",
        ["A robot vacuum for your desktop."] = "Masaüstün için bir robot süpürge.",
        ["The original RoboDust for macOS was made by Muhammad Raufan Yusup (muhraufan.com), and this is a port of it, with thanks. Windows port by CodeBlanks."] =
            "Orijinal macOS için RoboDust'ı Muhammad Raufan Yusup (muhraufan.com) yaptı; bu, teşekkürlerimizle onun Windows'a taşınmış hâli. Windows sürümü: CodeBlanks.",
        ["Cat sounds: Elix, recorded by Joseph Sardin for BigSoundBank (CC0)."] = "Kedi sesleri: Elix, Joseph Sardin tarafından BigSoundBank için kaydedildi (CC0).",

        // Notes.
        ["RoboDust couldn't read your desktop from Explorer, so here's the sample mess."] = "RoboDust masaüstünü Explorer'dan okuyamadı, bu yüzden örnek dağınıklığı açtı.",
        ["Your desktop is already empty, so here's the sample mess instead."] = "Masaüstün zaten boş, onun yerine örnek dağınıklık geldi.",
        ["Couldn't start: Direct3D 11 isn't available on this computer."] = "Başlatılamadı: bu bilgisayarda Direct3D 11 yok.",

        // Results.
        ["Permanently deleted {0} item"] = "{0} öğe kalıcı olarak silindi",
        ["Permanently deleted {0} items"] = "{0} öğe kalıcı olarak silindi",
        ["Moved {0} item to the Recycle Bin"] = "{0} öğe Geri Dönüşüm Kutusu'na taşındı",
        ["Moved {0} items to the Recycle Bin"] = "{0} öğe Geri Dönüşüm Kutusu'na taşındı",
        ["{0} couldn't be deleted and stayed on your desktop."] = "{0} öğe silinemedi ve masaüstünde kaldı.",
        ["{0} couldn't be moved and stayed on your desktop."] = "{0} öğe taşınamadı ve masaüstünde kaldı.",
        ["{0} kept, as you chose."] = "{0} öğe, seçtiğin gibi bırakıldı.",
        ["{0} left alone for safety."] = "{0} öğeye güvenlik için dokunulmadı.",
        ["Nothing was changed"] = "Hiçbir şey değişmedi",
        ["Bringing items back…"] = "Öğeler geri getiriliyor…",
        ["{0} are still in the Recycle Bin."] = "{0} öğe hâlâ Geri Dönüşüm Kutusu'nda.",
        ["Brought back {0} item"] = "{0} öğe geri getirildi",
        ["Brought back {0} items"] = "{0} öğe geri getirildi",
        ["Your desktop wasn't sorted"] = "Masaüstün düzenlenmedi",
        ["Windows is arranging your icons automatically. To use Tidy up, right-click the desktop, open View and turn off Auto arrange icons."] =
            "Windows simgelerini kendisi diziyor. Toparla'yı kullanmak için masaüstüne sağ tıkla, Görünüm'ü aç ve Simgeleri otomatik düzenle'yi kapat.",
        ["Tidy up didn't finish"] = "Toparlama tamamlanmadı",
        ["Explorer didn't accept every move. No files were changed."] = "Explorer her taşımayı kabul etmedi. Hiçbir dosya değişmedi.",
        ["Putting icons back…"] = "Simgeler geri konuyor…",
        ["Icons are back where they were"] = "Simgeler eski yerlerinde",
        [" Align icons to grid is on, so Windows may nudge them onto its grid."] = " Simgeleri kılavuza hizala açık, Windows onları ızgaraya biraz kaydırabilir.",
        ["Sorted {0} items into columns"] = "{0} öğe sütunlara dizildi",
        ["Sorted {0} item into columns"] = "{0} öğe sütunlara dizildi",
        ["Only the icons moved. Your files are exactly where they were."] = "Sadece simgeler yer değiştirdi. Dosyaların tam olarak oldukları yerde.",

        // Panel: header and setup.
        ["Robot vacuum for your desktop"] = "Masaüstün için robot süpürge",
        ["Sound"] = "Ses",
        ["Clean"] = "Temizle",
        ["Sample mess"] = "Örnek dağınıklık",
        ["My real desktop"] = "Gerçek masaüstüm",
        ["After cleaning"] = "Temizlikten sonra",
        ["Tidy up"] = "Toparla",
        ["Recycle Bin"] = "Geri Dönüşüm",
        ["Delete"] = "Sil",
        [" RoboDust asks for a final click first."] = " RoboDust önce son bir tıklama ister.",
        ["Sorts everything into neat columns by type, automatically."] = "Her şeyi türüne göre düzgün sütunlara kendiliğinden dizer.",
        ["Moves everything to the Recycle Bin, where you can still get it back."] = "Her şeyi Geri Dönüşüm Kutusu'na taşır, oradan yine geri alabilirsin.",
        ["Permanently deletes everything."] = "Her şeyi kalıcı olarak siler.",
        ["Don't ask me, just clean up"] = "Bana sorma, temizle gitsin",
        ["With no final click, RoboDust will permanently delete everything it collects after a 10-second countdown."] =
            "Son tıklama olmadan RoboDust, topladığı her şeyi 10 saniyelik geri sayımdan sonra kalıcı olarak siler.",
        ["Clear my windows so I can watch"] = "İzleyebilmem için pencerelerimi kaldır",
        ["I have a cat"] = "Kedim var",
        ["Start cleaning"] = "Temizliğe başla",
        ["The sample mess is made up, so nothing real is touched."] = "Örnek dağınıklık uydurma, gerçek hiçbir şeye dokunulmaz.",
        ["RoboDust will rearrange your real desktop icons. Your files don't move."] = "RoboDust gerçek masaüstü simgelerinin yerini değiştirecek. Dosyaların yerinden oynamaz.",
        ["RoboDust will move your real files to the Recycle Bin. It leaves anything locked, just changed, a shortcut, or a code project alone."] =
            "RoboDust gerçek dosyalarını Geri Dönüşüm Kutusu'na taşıyacak. Kilitli, yeni değişmiş, kısayol olan ya da kod projesi olan hiçbir şeye dokunmaz.",
        ["RoboDust will permanently delete your real files. It leaves anything locked, just changed, a shortcut, or a code project alone."] =
            "RoboDust gerçek dosyalarını kalıcı olarak silecek. Kilitli, yeni değişmiş, kısayol olan ya da kod projesi olan hiçbir şeye dokunmaz.",

        // Panel: support card.
        ["Thank you!"] = "Teşekkürler!",
        [" That means a lot to one small robot."] = " Küçük bir robot için çok şey ifade ediyor.",
        ["Close"] = "Kapat",
        ["Made you smile?"] = "Yüzünü güldürdü mü?",
        [" A star on GitHub or a coffee helps CodeBlanks keep RoboDust for Windows going. The original was made by Raufan for the Mac."] =
            " GitHub'da bir yıldız ya da bir kahve, CodeBlanks'in RoboDust for Windows'u geliştirmeye devam etmesine yardım eder. Orijinalini Raufan Mac için yaptı.",
        ["★  Star on GitHub"] = "★  GitHub'da yıldız ver",
        ["Buy CodeBlanks a coffee"] = "CodeBlanks'e bir kahve ısmarla",
        ["No thanks"] = "Hayır, teşekkürler",

        // Panel: result card and preparing.
        ["Undo"] = "Geri al",
        ["Done"] = "Tamam",
        ["Copying your icons…"] = "Simgelerin kopyalanıyor…",
        ["{0} of {1}"] = "{0} / {1}",

        // Panel: running.
        ["Battery"] = "Pil",
        ["Bin"] = "Hazne",
        ["of {0} items"] = "{0} öğeden",
        ["collected"] = "toplandı",
        ["elapsed"] = "geçen süre",
        ["Deleting {0} items in {1}…"] = "{0} öğe {1} saniye içinde siliniyor…",
        ["Permanently delete {0} items?"] = "{0} öğe kalıcı olarak silinsin mi?",
        ["Move {0} items to the Recycle Bin?"] = "{0} öğe Geri Dönüşüm Kutusu'na taşınsın mı?",
        ["This can't be undone once it starts."] = "Başladıktan sonra geri alınamaz.",
        ["Stop and put everything back"] = "Durdur ve her şeyi geri koy",
        ["Deleting…"] = "Siliniyor…",
        ["Moving to the Recycle Bin…"] = "Geri Dönüşüm Kutusu'na taşınıyor…",
        ["Arranging your icons…"] = "Simgelerin diziliyor…",
        ["Sorting your icons into columns…"] = "Simgelerin sütunlara diziliyor…",
        ["{0} items moved to the Recycle Bin"] = "{0} öğe Geri Dönüşüm Kutusu'na taşındı",
        ["{0} items deleted"] = "{0} öğe silindi",
        ["Sorted into columns"] = "Sütunlara dizildi",
        ["That was the sample mess, so nothing real changed. Put everything back to finish."] =
            "Bu örnek dağınıklıktı, gerçek hiçbir şey değişmedi. Bitirmek için her şeyi geri koy.",
        ["Put everything back"] = "Her şeyi geri koy",
        ["▶  Resume"] = "▶  Devam et",
        ["❚❚  Pause"] = "❚❚  Duraklat",
        ["✕  Stop"] = "✕  Durdur",
        ["Stopping before the end changes nothing. Esc works too."] = "Bitmeden durdurursan hiçbir şey değişmez. Esc de çalışır.",
        ["Esc stops and brings your desktop back. Try dragging the robot, or throwing an icon at it."] =
            "Esc durdurur ve masaüstünü geri getirir. Robotu sürüklemeyi ya da ona bir simge fırlatmayı dene.",
        ["This is the sample mess, so nothing real will change."] = "Bu örnek dağınıklık, gerçek hiçbir şey değişmeyecek.",
        ["{0} in files"] = "dosyalarda {0}",
        ["{0} folder"] = "{0} klasör",
        ["{0} folders"] = "{0} klasör",
        [", plus "] = ", ayrıca ",
        ["This can't be undone."] = "Bu geri alınamaz.",
        ["You can get them back from the Recycle Bin."] = "Geri Dönüşüm Kutusu'ndan geri alabilirsin.",
        ["Your Desktop syncs with OneDrive, so these will also go from your other devices."] =
            "Masaüstün OneDrive ile eşitleniyor, bu yüzden bunlar diğer cihazlarından da gidecek.",
        ["Review items"] = "Öğeleri gözden geçir",
        ["Delete permanently"] = "Kalıcı olarak sil",
        ["Move to Recycle Bin"] = "Geri Dönüşüm Kutusu'na taşı",
        ["bytes"] = "bayt",
        ["1 byte"] = "1 bayt",
    };
}
