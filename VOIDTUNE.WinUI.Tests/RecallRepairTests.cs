using System.Linq;
using System.Text.RegularExpressions;
using VOIDTUNE.WinUI.Services;

namespace VOIDTUNE.WinUI.Tests;

/// <summary>
/// Guards for the 0.8.22 fixes: tweaks that hit the wrong GPU or starved the shell, and the
/// startup repair that cleans up after them.
/// </summary>
public class RecallRepairTests
{
    private static string Commands(Models.Tweak t) => string.Join("\n", t.ApplyCmd, t.RevertCmd, t.FallbackCmd);

    [Fact]
    public void No_tweak_hard_codes_a_display_adapter_index()
    {
        // \0000 is whichever adapter enumerated first, often the iGPU on a machine with a discrete card.
        var adapterKey = new Regex(@"HKLM\\SYSTEM\\CurrentControlSet\\Control\\Class\\\{4d36e968-e325-11ce-bfc1-08002be10318\}\\\d{4}", RegexOptions.IgnoreCase);
        var bad = TweakCatalog.All
            .Where(t => adapterKey.Matches(Commands(t)).Any(m => !m.Value.Equals(HardwareInfo.GpuClassKey, System.StringComparison.OrdinalIgnoreCase)))
            .Select(t => t.Id).ToList();
        Assert.True(bad.Count == 0, $"Tweaks writing to a fixed display adapter index: {string.Join(", ", bad)}. Use HardwareInfo.GpuClassKey.");
    }

    [Fact]
    public void No_tweak_lowers_the_priority_of_shell_processes()
    {
        string[] shell = { "sihost.exe", "ctfmon.exe", "fontdrvhost.exe", "explorer.exe", "dwm.exe", "csrss.exe", "StartMenuExperienceHost.exe" };
        var bad = TweakCatalog.All
            .Where(t => shell.Any(exe => t.ApplyCmd.Contains($@"Image File Execution Options\{exe}\PerfOptions", System.StringComparison.OrdinalIgnoreCase)))
            .Select(t => t.Id).ToList();
        Assert.True(bad.Count == 0, $"Tweaks lowering shell process priority: {string.Join(", ", bad)}");
    }

    [Fact]
    public void Startup_repair_never_deletes_a_value_a_current_tweak_writes()
    {
        // Otherwise every launch would silently undo a tweak the user just applied.
        var clashes = RecallRepairService.RemovedTweakValues
            .SelectMany(v => TweakCatalog.All
                .Where(t => Regex.IsMatch(t.ApplyCmd, Regex.Escape(v.Key) + @"""?\s+/v\s+""?" + Regex.Escape(v.Name) + @"\b", RegexOptions.IgnoreCase))
                .Select(t => $"{t.Id} writes {v.Name}"))
            .ToList();
        Assert.True(clashes.Count == 0, string.Join("; ", clashes));
    }

    [Fact]
    public void Removed_tweaks_are_gone_from_the_catalog()
    {
        Assert.DoesNotContain(TweakCatalog.All, t => t.Id == "pow7");
    }
}
