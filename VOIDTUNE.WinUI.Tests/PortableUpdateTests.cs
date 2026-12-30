using System.Diagnostics;
using System.IO.Compression;
using VOIDTUNE.WinUI.Services;

namespace VOIDTUNE.WinUI.Tests;

public class PortableUpdateTests
{
    [Fact]
    public void Portable_update_replaces_files_in_a_folder_with_accents_and_apostrophes()
    {
        if (!OperatingSystem.IsWindows()) return;
        string root = Directory.CreateTempSubdirectory("voidtune-update-test").FullName;
        try
        {
            string app = Directory.CreateDirectory(Path.Combine(root, "O'Brien O\u2019Brien \u00e7\u00e3o")).FullName;
            string work = Directory.CreateDirectory(Path.Combine(root, "work")).FullName;
            string build = Directory.CreateDirectory(Path.Combine(root, "build")).FullName;
            File.WriteAllText(Path.Combine(app, "version.txt"), "old");
            File.WriteAllText(Path.Combine(build, "version.txt"), "new");
            string zip = Path.Combine(work, "update.zip");
            ZipFile.CreateFromDirectory(build, zip);

            // No VOIDTUNE.exe in the package, so the relaunch at the end does nothing.
            string script = UpdateService.WritePortableSwap(zip, app, pid: int.MaxValue);
            using var p = Process.Start(new ProcessStartInfo(CommandRunner.PowerShellPath,
                $"-NoProfile -ExecutionPolicy Bypass -File \"{script}\"") { UseShellExecute = false, CreateNoWindow = true })!;
            Assert.True(p.WaitForExit(60_000));

            Assert.Equal("new", File.ReadAllText(Path.Combine(app, "version.txt")));
            Assert.False(Directory.Exists(work));
        }
        finally { Directory.Delete(root, recursive: true); }
    }
}
