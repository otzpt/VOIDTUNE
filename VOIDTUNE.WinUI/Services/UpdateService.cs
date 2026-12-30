using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.Json;
using System.Threading.Tasks;
using Microsoft.Win32;

namespace VOIDTUNE.WinUI.Services;

public sealed record UpdateInfo(string Version, string Notes, string ZipUrl, string MsiUrl, string PageUrl, string ZipSha256, string MsiSha256);

/// <summary>
/// In-app updater. Checks the latest GitHub release, compares versions and applies the
/// update — MSI (msiexec major upgrade) for installed users, a self-extracting ZIP swap
/// for portable users.
/// </summary>
public static class UpdateService
{
    /// <summary>Current app version. Keep in sync with the .csproj &lt;Version&gt; and the release tag.</summary>
    public const string CurrentVersion = "0.8.22";

    private const string LatestApi = "https://api.github.com/repos/otzpt/VOIDTUNE/releases/latest";
    private const string RegPath = @"SOFTWARE\VOIDTUNE";
    private const string ReleaseDownloadPrefix = "https://github.com/otzpt/VOIDTUNE/releases/download/";

    /// <summary>The most recent update found by CheckAsync (so the Settings page can show it after navigation).</summary>
    public static UpdateInfo? Pending { get; private set; }

    /// <summary>True when launched from an MSI install (the installer writes InstallPath).</summary>
    public static bool IsInstalled
    {
        get
        {
            try
            {
                using var k = Registry.LocalMachine.OpenSubKey(RegPath);
                return k?.GetValue("InstallPath") is string p && p.Length > 0;
            }
            catch { return false; }
        }
    }

    /// <summary>Whether the startup auto-check is enabled (default on). Stored under HKCU.</summary>
    public static bool AutoCheckEnabled
    {
        get
        {
            try
            {
                using var k = Registry.CurrentUser.OpenSubKey(RegPath);
                return k?.GetValue("AutoUpdateCheck") is int v ? v != 0 : true;
            }
            catch { return true; }
        }
        set
        {
            try
            {
                using var k = Registry.CurrentUser.CreateSubKey(RegPath);
                k?.SetValue("AutoUpdateCheck", value ? 1 : 0, RegistryValueKind.DWord);
            }
            catch { /* ignore */ }
        }
    }

    /// <summary>Returns update info if the latest release is newer than the running build, else
    /// null. Throws when the check itself fails, so callers can tell that apart from "up to date".</summary>
    public static async Task<UpdateInfo?> CheckAsync()
    {
        using var http = new HttpClient { Timeout = TimeSpan.FromSeconds(15) };
        http.DefaultRequestHeaders.UserAgent.ParseAdd("VOIDTUNE-Updater");
        http.DefaultRequestHeaders.Accept.ParseAdd("application/vnd.github+json");

        string json = await http.GetStringAsync(LatestApi);
        using var doc = JsonDocument.Parse(json);
        var root = doc.RootElement;

        string tag = root.TryGetProperty("tag_name", out var t) ? t.GetString() ?? "" : "";
        string latest = tag.TrimStart('v', 'V');
        // The version ends up inside generated PowerShell, so only digits and dots may pass.
        if (!System.Text.RegularExpressions.Regex.IsMatch(latest, @"^\d+(\.\d+){0,3}$")) return null;
        if (!IsNewer(latest, CurrentVersion)) return null;

        string notes = root.TryGetProperty("body", out var b) ? b.GetString() ?? "" : "";
        string page = root.TryGetProperty("html_url", out var h) ? h.GetString() ?? "" : "";

        string zip = "", msi = "", zipHash = "", msiHash = "";
        if (root.TryGetProperty("assets", out var assets) && assets.ValueKind == JsonValueKind.Array)
        {
            foreach (var a in assets.EnumerateArray())
            {
                string name = a.TryGetProperty("name", out var n) ? n.GetString() ?? "" : "";
                string url = a.TryGetProperty("browser_download_url", out var u) ? u.GetString() ?? "" : "";
                string digest = a.TryGetProperty("digest", out var d) ? d.GetString() ?? "" : "";
                string hash = digest.StartsWith("sha256:", StringComparison.Ordinal) ? digest[7..] : "";
                if (name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase)) { zip = url; zipHash = hash; }
                else if (name.EndsWith(".msi", StringComparison.OrdinalIgnoreCase)) { msi = url; msiHash = hash; }
            }
        }
        Pending = new UpdateInfo(latest, notes, zip, msi, page, zipHash, msiHash);
        return Pending;
    }

    /// <summary>Downloads and starts applying the update. On success the caller must exit the app.</summary>
    public static async Task<(bool started, string message)> DownloadAndApplyAsync(UpdateInfo info, IProgress<string>? progress)
    {
        bool installed = IsInstalled;
        // The single-file exe runs from an extraction folder under %TEMP%, so swapping files there
        // would leave the user's exe on the old version.
        if (!installed && !string.Equals(Path.GetDirectoryName(Environment.ProcessPath),
                AppContext.BaseDirectory.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase))
            return (false, $"The standalone version can't update itself. Download the new one from {info.PageUrl}");
        string url = installed && info.MsiUrl.Length > 0 ? info.MsiUrl : info.ZipUrl;
        if (url.Length == 0) url = info.MsiUrl.Length > 0 ? info.MsiUrl : info.ZipUrl;
        if (url.Length == 0) return (false, "No downloadable asset was found on the release.");

        // SIMPLIFICATION: the digest comes from the same GitHub API as the file, so this catches
        // corruption and tampering in transit but not a compromised release. Closing that gap
        // needs signed release builds and a pinned certificate or public key in this file.
        bool isMsi = url.EndsWith(".msi", StringComparison.OrdinalIgnoreCase);
        string expectedHash = isMsi ? info.MsiSha256 : info.ZipSha256;
        if (!url.StartsWith(ReleaseDownloadPrefix, StringComparison.OrdinalIgnoreCase))
            return (false, "Update refused: the download is not hosted on this project's GitHub releases.");
        if (expectedHash.Length == 0)
            return (false, "Update refused: the release has no published SHA-256 digest.");

        try
        {
            string file;
            progress?.Report("Downloading update…");
            using (var http = new HttpClient { Timeout = TimeSpan.FromMinutes(5) })
            {
                http.DefaultRequestHeaders.UserAgent.ParseAdd("VOIDTUNE-Updater");
                var bytes = await http.GetByteArrayAsync(url);
                if (!Convert.ToHexString(SHA256.HashData(bytes)).Equals(expectedHash, StringComparison.OrdinalIgnoreCase))
                    return (false, "Update refused: the download does not match the release's SHA-256 digest.");

                // Not %TEMP%: the helper script and the package run elevated after this process
                // exits, so the normal user must not be able to replace them in between.
                file = Path.Combine(AdminDirectory.Create("VOIDTUNE-update"), $"update{(isMsi ? ".msi" : ".zip")}");
                await File.WriteAllBytesAsync(file, bytes);
            }

            if (isMsi)
            {
                progress?.Report("Preparing update…");
                LaunchMsiSwap(file);
            }
            else
            {
                progress?.Report("Preparing portable update…");
                LaunchPortableSwap(file);
            }
            return (true, "Update started. VOIDTUNE will now close to finish updating.");
        }
        catch (Exception ex)
        {
            return (false, $"Update failed: {ex.Message}");
        }
    }

    // Writes a helper script that waits for this process to exit, runs the MSI fully silently
    // (no point showing the wizard again — the user already chose to update from inside the
    // app), then relaunches. Waiting for our own exit first — rather than racing msiexec's file
    // copy against Application.Current.Exit() returning — avoids a "file in use" install failure;
    // the MSI's own util:CloseApplication is a second safety net, not the primary mechanism.
    private static void LaunchMsiSwap(string msiPath)
    {
        string exe = Path.Combine("C:\\Program Files\\VOIDTUNE", "VOIDTUNE.exe");
        try
        {
            using var k = Registry.LocalMachine.OpenSubKey(RegPath);
            if (k?.GetValue("InstallPath") is string p && p.Length > 0)
                exe = Path.Combine(p, "VOIDTUNE.exe");
        }
        catch { /* fall back to the default Program Files path */ }

        int pid = Environment.ProcessId;
        string dir = Path.GetDirectoryName(msiPath)!;
        string script = Path.Combine(dir, "update.ps1");
        string log = Path.Combine(dir, "update.log");

        string body = string.Join("\n", new[]
        {
            "$ErrorActionPreference='SilentlyContinue'",
            // Bounded: this depends entirely on VOIDTUNE.exe actually exiting after
            // Application.Current.Exit() -- true on every path that reaches here today,
            // but with no fallback if a future shutdown handler ever hangs instead. 30s
            // (75 * 400ms) is generous for a clean exit and still finite either way.
            $"$vtWaited = 0; while ((Get-Process -Id {pid} -EA SilentlyContinue) -and $vtWaited -lt 30000) {{ Start-Sleep -Milliseconds 400; $vtWaited += 400 }}",
            "Start-Sleep -Seconds 1",
            // No -Verb RunAs: this script's own process already inherited VOIDTUNE.exe's
            // elevated token (requireAdministrator manifest), so msiexec runs elevated too
            // without a second UAC prompt popping up after the app has already closed.
            $"$p = Start-Process msiexec.exe -ArgumentList '/i \"{msiPath}\" /qn /norestart /l*v \"{log}\"' -Wait -PassThru",
            // On failure the folder stays, so the log can be read.
            $"if ($p.ExitCode -in 0,3010) {{ Remove-Item '{dir}' -Recurse -Force }} else {{ {ShowFailure($"Windows Installer returned $($p.ExitCode). Log: {log}")} }}",
            $"if (Test-Path '{Quoted(exe)}') {{ Start-Process '{Quoted(exe)}' }}",
        });
        File.WriteAllText(script, body, ScriptEncoding);

        Process.Start(new ProcessStartInfo(CommandRunner.PowerShellPath,
            $"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"{script}\"")
        { UseShellExecute = true });
    }

    // Windows PowerShell reads a script without a BOM as ANSI, which breaks accented paths.
    private static readonly System.Text.Encoding ScriptEncoding = new System.Text.UTF8Encoding(true);

    /// <summary>Escapes a path for a single-quoted PowerShell string. Curly quotes end one too.</summary>
    private static string Quoted(string path) =>
        System.Text.RegularExpressions.Regex.Replace(path, "['\u2018\u2019\u201A\u201B]", "$0$0");

    // The app has already closed, so a failed update would otherwise look like nothing happened.
    private static string ShowFailure(string reason) =>
        "Add-Type -AssemblyName System.Windows.Forms; [void][Windows.Forms.MessageBox]::Show(" +
        $"\"The update failed. {reason} Download VOIDTUNE again from https://github.com/otzpt/VOIDTUNE/releases\", 'VOIDTUNE')";

    private static void LaunchPortableSwap(string zipPath)
    {
        string script = WritePortableSwap(zipPath, AppContext.BaseDirectory.TrimEnd('\\'), Environment.ProcessId);
        Process.Start(new ProcessStartInfo(CommandRunner.PowerShellPath,
            $"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"{script}\"")
        { UseShellExecute = true });
    }

    // Writes a helper script that waits for this process to exit, swaps the files and relaunches.
    internal static string WritePortableSwap(string zipPath, string appDir, int pid)
    {
        string exe = Path.Combine(appDir, "VOIDTUNE.exe");
        string dir = Path.GetDirectoryName(zipPath)!;
        string script = Path.Combine(dir, "update.ps1");

        string body = string.Join("\n", new[]
        {
            "$ErrorActionPreference='SilentlyContinue'",
            // Bounded: this depends entirely on VOIDTUNE.exe actually exiting after
            // Application.Current.Exit() -- true on every path that reaches here today,
            // but with no fallback if a future shutdown handler ever hangs instead. 30s
            // (75 * 400ms) is generous for a clean exit and still finite either way.
            $"$vtWaited = 0; while ((Get-Process -Id {pid} -EA SilentlyContinue) -and $vtWaited -lt 30000) {{ Start-Sleep -Milliseconds 400; $vtWaited += 400 }}",
            "Start-Sleep -Seconds 1",
            $"$tmp = '{Quoted(Path.Combine(dir, "files"))}'",
            "try {",
            $"Expand-Archive -Path '{Quoted(zipPath)}' -DestinationPath $tmp -Force -ErrorAction Stop",
            // copy extracted tree over the app folder (handles an optional top-level folder)
            "$src = if ((Get-ChildItem $tmp -File).Count -eq 0 -and (Get-ChildItem $tmp -Directory).Count -eq 1) { (Get-ChildItem $tmp -Directory)[0].FullName } else { $tmp }",
            $"Copy-Item -Path (Join-Path $src '*') -Destination '{Quoted(appDir)}' -Recurse -Force -ErrorAction Stop",
            $"}} catch {{ {ShowFailure("$_ Some files may be missing or mixed.")} }}",
            $"Remove-Item '{Quoted(dir)}' -Recurse -Force",
            $"Start-Process '{Quoted(exe)}'",
        });
        File.WriteAllText(script, body, ScriptEncoding);
        return script;
    }

    private static bool IsNewer(string latest, string current)
    {
        var lv = Parse(latest);
        var cv = Parse(current);
        return lv != null && cv != null && lv > cv;
    }

    // Reads the leading numeric components (a.b.c.d) and ignores any pre-release suffix.
    // Uses all four fields so a four-part hotfix bump still registers as newer.
    private static Version? Parse(string v)
    {
        var nums = new List<int>();
        foreach (var part in v.Split('.', '-', '+', ' '))
        {
            if (int.TryParse(part, out int n)) nums.Add(n);
            else break;
        }
        while (nums.Count < 4) nums.Add(0);
        try { return new Version(nums[0], nums[1], nums[2], nums[3]); }
        catch { return null; }
    }
}
