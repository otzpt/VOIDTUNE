using System.Security.AccessControl;
using System.Security.Principal;
using VOIDTUNE.WinUI.Services;

namespace VOIDTUNE.WinUI.Tests;

/// <summary>
/// Files that VOIDTUNE runs elevated must not be replaceable by the normal user. These need real
/// Windows file locking and ACLs, and elevation for the ACL test, so they do nothing elsewhere.
/// </summary>
public class ElevatedFileTests
{
    [Fact]
    public async Task A_script_runs_but_cannot_be_changed_while_running()
    {
        if (!OperatingSystem.IsWindows()) return;
        var r = await CommandRunner.ExecAsync(
            "PS:try { Set-Content -LiteralPath $PSCommandPath -Value 'x' -ErrorAction Stop; 'changed' } catch { 'write-locked' }; " +
            "try { Move-Item -LiteralPath $PSCommandPath -Destination \"$PSCommandPath.old\" -ErrorAction Stop; 'moved' } catch { 'move-locked' }");
        Assert.True(r.Ok, r.Output);
        Assert.Equal(new[] { "write-locked", "move-locked" },
            r.Output.Split('\n', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries));
    }

    [Fact]
    public void Admin_directory_is_closed_to_normal_users()
    {
        if (!OperatingSystem.IsWindows() || !Environment.IsPrivilegedProcess) return;
        string path = AdminDirectory.Create("voidtune-test");
        try
        {
            var admins = new SecurityIdentifier(WellKnownSidType.BuiltinAdministratorsSid, null);
            var system = new SecurityIdentifier(WellKnownSidType.LocalSystemSid, null);
            string file = Path.Combine(path, "file.txt");
            File.WriteAllText(file, "x");

            var acl = new DirectoryInfo(path).GetAccessControl();
            Assert.True(acl.AreAccessRulesProtected);
            Assert.Equal(admins, acl.GetOwner(typeof(SecurityIdentifier)));
            foreach (FileSystemSecurity s in new FileSystemSecurity[] { acl, new FileInfo(file).GetAccessControl() })
                Assert.All(s.GetAccessRules(true, true, typeof(SecurityIdentifier)).Cast<FileSystemAccessRule>(),
                    rule => Assert.Contains(rule.IdentityReference, new IdentityReference[] { admins, system }));
        }
        finally { Directory.Delete(path, recursive: true); }
    }
}
