using System;
using System.IO;
using System.Security.AccessControl;
using System.Security.Principal;

namespace VOIDTUNE.WinUI.Services;

/// <summary>
/// Creates directories only Administrators and SYSTEM can access, for files that are run elevated
/// after this process has exited and can no longer hold a lock on them.
/// </summary>
internal static class AdminDirectory
{
    /// <summary>Creates a new randomly named directory in ProgramData. Requires elevation.</summary>
    public static string Create(string prefix)
    {
        var admins = new SecurityIdentifier(WellKnownSidType.BuiltinAdministratorsSid, null);
        var system = new SecurityIdentifier(WellKnownSidType.LocalSystemSid, null);

        var acl = new DirectorySecurity();
        acl.SetAccessRuleProtection(isProtected: true, preserveInheritance: false);
        acl.SetOwner(admins);   // an owner can always rewrite the ACL, so it must not be the user
        foreach (var sid in new[] { admins, system })
            acl.AddAccessRule(new FileSystemAccessRule(sid, FileSystemRights.FullControl,
                InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit, PropagationFlags.None, AccessControlType.Allow));

        // Directly in ProgramData, not in a VOIDTUNE subfolder: a normal user could create that
        // parent first and then rename or replace anything inside it.
        var dir = new DirectoryInfo(Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), $"{prefix}-{Guid.NewGuid():N}"));
        dir.Create(acl);
        return dir.FullName;
    }
}
