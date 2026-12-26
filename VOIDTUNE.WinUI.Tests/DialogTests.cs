using System.Text.RegularExpressions;

namespace VOIDTUNE.WinUI.Tests;

public class DialogTests
{
    [Fact]
    public void Every_dialog_waits_its_turn()
    {
        // WinUI throws when a second ContentDialog opens. The views need WinUI to run, so read the source.
        var files = Directory.GetFiles(ViewsFolder(), "*.cs");
        Assert.Contains(files, f => Path.GetFileName(f) == "DialogQueue.cs");
        var direct = files.Where(f => Path.GetFileName(f) != "DialogQueue.cs"
                                      && Regex.IsMatch(File.ReadAllText(f), @"\.ShowAsync\(\s*\)"))
                          .Select(Path.GetFileName);
        Assert.Empty(direct);
    }

    private static string ViewsFolder([System.Runtime.CompilerServices.CallerFilePath] string here = "") =>
        Path.Combine(Path.GetDirectoryName(here)!, "..", "VOIDTUNE.WinUI", "Views");
}
