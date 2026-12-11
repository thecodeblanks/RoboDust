# RoboDust for Windows

A robot vacuum for your Windows desktop. It drives around your screen and eats your files.

[Türkçe için aşağı inin](#türkçe)

<a href="https://buymeacoffee.com/codeblanks"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy CodeBlanks a coffee" height="50"></a>

![RoboDust for Windows cleaning the sample mess, with the cat watching](docs/robodust.jpg)

**RoboDust was created by [Raufan](https://muhraufan.com).** This is a Windows port of the original [RoboDust for macOS](https://github.com/muhraufan/robodust) (MIT). The original app is the idea and the reference for the behaviour, the look and the safety rules. The Windows version is a new implementation, see [Credits](#credits).

> **Status: 1.0.0.** The robot, the dock, the cat, the sounds and the shaders are ported line by line from [the original macOS sources](https://github.com/muhraufan/robodust) (commit `9b136ad`). The Windows desktop layer (reading the icons, the overlay window just above the desktop) started from [Rug for Windows](https://github.com/thecodeblanks/Rug).

## Thank you, Raufan

This project exists because of [RoboDust for macOS](https://github.com/muhraufan/robodust) by [Raufan](https://muhraufan.com). The idea, the design, the lidar sweep, the bin that fills up, the cat, and the care taken before anything is deleted are all his work. We only brought it to Windows.

Thank you for making something this fun and sharing it as open source. If you enjoy RoboDust:

- star [the original repository](https://github.com/muhraufan/robodust),
- try the Mac version or the browser demo at [robodust.muhraufan.com](https://robodust.muhraufan.com),
- and if it made you smile, [buy him a coffee](https://www.buymeacoffee.com/notmegapixels).

If you build on this port, please keep his name and the [original license](LICENSE-robodust-macos) with your copy, as he asked.

## Support the Windows port

If RoboDust for Windows made you smile, [star this repository](https://github.com/thecodeblanks/RoboDust) or [buy CodeBlanks a coffee](https://buymeacoffee.com/codeblanks). It helps keep the port going.

<a href="https://buymeacoffee.com/codeblanks"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy CodeBlanks a coffee" height="50"></a>

## Yes, it will really delete things

So, like the original, it is careful about it:

- Until the very end nothing changes. The robot eats pictures of your files, not your files.
- Recycle Bin and Delete ask for one last click, and you can untick anything you want to keep.
- It leaves alone anything changed in the last 10 minutes, read-only and system files, folders with a `.git` inside, shortcuts and programs, and items on the shared Public desktop.
- Recycle Bin keeps Windows' own warning when something is too big to be recycled, so nothing is deleted for good without you saying so.
- There is a sample mess with no files behind it, for when you only want to watch the robot.

## Languages

RoboDust speaks English and Turkish. It follows your Windows display language, and you can switch it from the tray icon's menu under **Language**.

## Download

Get `RoboDust-1.0.0-win-x64.zip` from [Releases](https://github.com/thecodeblanks/RoboDust/releases), unzip it anywhere and run `RoboDust.exe`. Keep all the files together.

**RoboDust needs the [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/download/dotnet/8.0).** If it is missing, Windows will ask you to install it the first time you open the app.

## Requirements

- Windows 10 or 11, 64-bit
- A graphics card with Direct3D 11 support
- [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/download/dotnet/8.0)

## Build

You need Visual Studio with the **.NET desktop development** and **Desktop development with C++** workloads, plus the .NET 8 SDK.

1. Open `RoboDust.slnx`.
2. Set the configuration to **Release | x64**.
3. Build and run the `RoboDust` project.

The build puts `RoboDust.exe` and `robodust_native.dll` in `RoboDust\bin\Release\net8.0-windows\`. Keep the two files together.

## Layout

| Folder | What it is |
|---|---|
| `RoboDust/` | C# app: control panel, tray icon, reading the desktop, icon and label pictures, wallpaper, file actions, settings |
| `robodust_native/` | C++: the simulation (`sim`, `cat`), the Direct3D 11 renderer and its HLSL shaders, the overlay window (`stage`), the synthesised sound (`audio`, XAudio2), and the Shell calls (`desktop`, `fileops`) |

`RoboDust.exe --demo` starts the sample mess straight away, without clearing your windows. Add `--cat` to bring the cat along.

## Credits

- **RoboDust** for macOS by [Raufan](https://muhraufan.com) ([github.com/muhraufan/robodust](https://github.com/muhraufan/robodust)), MIT licensed. The idea, design, behaviour and sounds come from there. The meows are Elix, recorded by Joseph Sardin for [BigSoundBank](https://bigsoundbank.com/small-mewing-of-a-cat-s0098.html) (CC0).
- Windows desktop layer from [Rug for Windows](https://github.com/thecodeblanks/Rug) by CodeBlanks.
- Windows port: CodeBlanks ([codeblanks](https://codeblanks.com)).

If you like it, please star and support [the original](https://github.com/muhraufan/robodust) too.

## License

MIT. The Windows code is under [LICENSE](LICENSE). The original RoboDust code and assets are under [LICENSE-robodust-macos](LICENSE-robodust-macos), which must stay with every copy.

---

## Türkçe

Windows masaüstünüz için bir robot süpürge. Ekranınızda dolaşır ve dosyalarınızı yer.

**RoboDust'ı [Raufan](https://muhraufan.com) yaptı.** Bu proje, orijinal [macOS için RoboDust](https://github.com/muhraufan/robodust) uygulamasının (MIT) Windows'a taşınmış hâlidir. Fikir, davranış, görünüm ve güvenlik kuralları orijinalden gelir; Windows sürümü yeniden yazılmıştır.

> **Durum: 1.0.0.** Robot, dock, kedi, sesler ve shader'lar [orijinal macOS kaynaklarından](https://github.com/muhraufan/robodust) (commit `9b136ad`) satır satır taşındı. Windows masaüstü katmanı (ikonları okumak, masaüstünün hemen üstündeki overlay pencere) [Rug for Windows](https://github.com/thecodeblanks/Rug)'dan başladı.

### Teşekkürler, Raufan

Bu proje, [Raufan](https://muhraufan.com)'ın yaptığı [macOS için RoboDust](https://github.com/muhraufan/robodust) sayesinde var. Fikir, tasarım, lidar taraması, dolan toz torbası, kedi ve bir şey silinmeden önceki o özen tamamen onun emeği; biz yalnızca Windows'a taşıdık.

Bu kadar eğlenceli bir şeyi yapıp açık kaynak olarak paylaştığın için teşekkürler. RoboDust'ı sevdiyseniz [orijinal repoya](https://github.com/muhraufan/robodust) yıldız verin, Mac sürümünü veya tarayıcı demosunu [robodust.muhraufan.com](https://robodust.muhraufan.com) adresinde deneyin ve isterseniz [ona bir kahve ısmarlayın](https://www.buymeacoffee.com/notmegapixels).

Bu port üzerine bir şey yaparsanız, onun isteği üzerine adını ve [orijinal lisansı](LICENSE-robodust-macos) kopyanızda koruyun.

### Windows sürümüne destek

RoboDust for Windows hoşunuza gittiyse [bu repoya yıldız verin](https://github.com/thecodeblanks/RoboDust) ya da [CodeBlanks'e bir kahve ısmarlayın](https://buymeacoffee.com/codeblanks). Windows sürümünün gelişmeye devam etmesine yardım eder.

<a href="https://buymeacoffee.com/codeblanks"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="CodeBlanks'e bir kahve ısmarla" height="50"></a>

### İndirme ve gereksinimler

[Releases](https://github.com/thecodeblanks/RoboDust/releases) sayfasından `RoboDust-1.0.0-win-x64.zip` dosyasını indirin, istediğiniz yere çıkarın ve `RoboDust.exe`'yi çalıştırın. Dosyaları birbirinden ayırmayın.

**RoboDust için [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/download/dotnet/8.0) gerekir.** Yüklü değilse uygulamayı ilk açtığınızda Windows sizden yüklemenizi ister.

Ayrıca Windows 10 veya 11 (64 bit) ve Direct3D 11 destekli bir ekran kartı gerekir.

### Dil

RoboDust İngilizce ve Türkçe konuşur. Windows'un görüntü dilini izler; tepsi simgesinin menüsündeki **Dil** bölümünden değiştirebilirsin.

### Derleme

Derlemek için `RoboDust.slnx` dosyasını Visual Studio ile açın (**.NET desktop development** ve **Desktop development with C++** iş yükleri ve .NET 8 SDK gerekir), **Release | x64** seçin ve `RoboDust` projesini çalıştırın.
