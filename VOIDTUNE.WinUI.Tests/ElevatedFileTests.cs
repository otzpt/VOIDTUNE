using System.Security.AccessControl;
using System.Security.Principal;
using VOIDTUNE.WinUI.Services;

namespace VOIDTUNE.WinUI.Tests;

/// <summary>
/// Files that VOIDTUNE runs elevated must not be replaceable by the normal user. These need
/// Windows ACLs and elevation, so they do nothing elsewhere.
/// </summary>
public class ElevatedFileTests
{
    [Fact]
    public async Task Scripts_run_from_an_admin_directory_that_is_removed_afterwards()
    {
        if (!OperatingSystem.IsWindows() || !Environment.IsPrivilegedProcess) return;
        var r = await CommandRunner.ExecAsync("PS:$PSScriptRoot");
        Assert.True(r.Ok, r.Output);
        string programData = Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData);
        Assert.StartsWith(Path.Combine(programData, "VOIDTUNE-script-"), r.Output, StringComparison.OrdinalIgnoreCase);
        Assert.False(Directory.Exists(r.Output));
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
