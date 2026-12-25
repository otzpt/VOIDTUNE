using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.Win32;

namespace VOIDTUNE.WinUI.Services;

/// <summary>
/// Automatic startup repair for damage left behind by tweaks that older VOIDTUNE versions
/// shipped and later recalled as harmful. A Restore-tab button is not enough: most users will
/// never connect "my FPS dropped" to a specific registry value, so the app itself checks for
/// each recall's exact damage signature on every launch (it always runs elevated) and removes
/// it silently. Signature-based, not state-based — the applied-tweaks list drops removed IDs
/// on its first save after an update, so the registry itself is the only reliable witness.
/// </summary>
public static class RecallRepairService
{
    /// <summary>Human-readable descriptions of repairs performed this launch (empty = clean).</summary>
    public static List<string> RepairsDone { get; } = new();

    private const string ProcessorSettingsKey =
        @"SYSTEM\CurrentControlSet\Control\Power\PowerSettings\54533251-82be-4824-96c1-47b60b740d00";
    private const string BoostModeDefKey = ProcessorSettingsKey + @"\be337238-0d82-4146-a960-4f3749d470c7";
    private const string MinStateDefKey = ProcessorSettingsKey + @"\893dee8e-2bef-41e0-89c6-b55d0929964c";
    private const string MinCoresDefKey = ProcessorSettingsKey + @"\0cc5b647-c1df-4637-891a-dec35c318583";
    private const string BalancedGuid = "381b4222-f694-41f0-9685-ff5bb260df2e";
    private const string Ifeo = @"SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options";

    /// <summary>
    /// Values written by tweaks removed in 0.8.21, as (key under HKLM/HKCU, value, data VOIDTUNE wrote).
    /// None of them is read by Windows build 26200, and none exists on a stock install, so an exact
    /// match is ours and deleting it restores stock.
    /// </summary>
    internal static readonly (RegistryHive Hive, string Key, string Name, int Data)[] RemovedTweakValues =
    {
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\Session Manager\Kernel", "DistributeTimers", 1),     // cpu9
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\PriorityControl", "IRQ8Priority", 1),                // lat3
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\Power", "CpuEnergyPerfPref", 0),                     // ax1
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\GraphicsDrivers", "EnableAsyncPresentation", 1),     // gpu6
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\GraphicsDrivers", "D3D12ForceIndependentFlip", 1),   // gpu7
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\GraphicsDrivers", "EnableAsyncCompute", 1),          // gpu8
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\GraphicsDrivers", "EnableFrameBufferCompression", 0),// gpu9
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Control\GraphicsDrivers", "DisableShaderCache", 0),          // nx3
        (RegistryHive.LocalMachine, @"SOFTWARE\Microsoft\Windows\Dwm", "MaxQueuedBuffers", 2),                              // gpu10
        (RegistryHive.LocalMachine, @"SOFTWARE\Microsoft\Windows\CurrentVersion\Audio", "DisableProtectedAudioDG", 1),      // aud1
        (RegistryHive.LocalMachine, @"SYSTEM\CurrentControlSet\Services\Audiosrv", "PerfDisableAllLogging", 1),             // aud5
        (RegistryHive.CurrentUser,  @"Software\Microsoft\Windows\CurrentVersion\Audio", "AllowExclusiveModeOverride", 1),   // aud3
        (RegistryHive.CurrentUser,  @"Software\NVIDIA Corporation\Global\NvCplApi\Policies", "OverrideAdaptiveThreshold", 1), // nx1
        (RegistryHive.CurrentUser,  @"Software\NVIDIA Corporation\Global\NvCplApi\Policies", "HDCPEnabled", 0),             // nx4
        (RegistryHive.LocalMachine, HardwareInfo.DisplayClassKey + @"\0000", "NvCplEnableLinkedAdaptersAutoPowerDown", 0),  // nx5
        (RegistryHive.LocalMachine, HardwareInfo.DisplayClassKey + @"\0000", "DisablePowerGating", 1),                      // nx6
    };

    // Stock Balanced uses 60 on AC. The old revert wrote 50.
    private const string BalancedBoostPolicy =
        "powercfg -setacvalueindex " + BalancedGuid + " SUB_PROCESSOR PERFBOOSTPOL 60 && powercfg -setactive scheme_current";

    /// <summary>
    /// Commands that restore stock values for tweaks removed in 0.8.22, run once for each one still
    /// recorded as applied. cpu4 and gpu2 are absent because they wrote the stock value. The agx
    /// entries target \0000 because every released version wrote there.
    /// </summary>
    internal static readonly (string Id, string RevertCmd)[] RemovedTweakReverts =
    {
        ("cpu2", @"reg add ""HKLM\SYSTEM\CurrentControlSet\Control\PriorityControl"" /v Win32PrioritySeparation /t REG_DWORD /d 2 /f"),
        ("cpu7", @"reg delete ""HKLM\SOFTWARE\Policies\Microsoft\Power\PowerThrottling"" /v PowerThrottlingOff /f"),
        ("cpu11", @"reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile"" /v SystemResponsiveness /t REG_DWORD /d 20 /f"),
        ("hy1", @"reg delete ""HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Kernel"" /v HeteroPolicy /f"),
        ("ax2", BalancedBoostPolicy),
        ("lx1", BalancedBoostPolicy),
        ("gpu3", @"reg delete ""HKLM\SYSTEM\CurrentControlSet\Control\GraphicsDrivers"" /v TdrDelay /f"),
        ("gpu4", @"reg delete ""HKLM\SYSTEM\CurrentControlSet\Control\GraphicsDrivers"" /v ForceDirectFlip /f"),
        ("agx1", @"reg delete ""HKLM\" + HardwareInfo.DisplayClassKey + @"\0000"" /v PP_SclkDeepSleepDisable /f"),
        ("agx2", @"reg delete ""HKCU\Software\ATI\ACE\Settings\ADL\CWDDEPM"" /v ChillEnabled /f"),
        ("agx3", @"reg add ""HKLM\" + HardwareInfo.DisplayClassKey + @"\0000"" /v EnableUlps /t REG_DWORD /d 1 /f"),
        ("agx4", @"reg add ""HKLM\" + HardwareInfo.DisplayClassKey + @"\0000"" /v DisableDrmdmaPowerGating /t REG_DWORD /d 0 /f"),
        ("net5", @"reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile"" /v NetworkThrottlingIndex /t REG_DWORD /d 10 /f"),
        ("net12", "netsh int tcp set global rsc=enabled"),
        ("net13", "netsh int udp set global uro=enabled"),
        ("deb3", @"reg delete ""HKLM\SOFTWARE\Policies\Microsoft\Windows\Windows Search"" /v AllowCortana /f"),
        ("deb5", @"reg add ""HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\VisualEffects"" /v VisualFXSetting /t REG_DWORD /d 0 /f"),
        ("deb7", "sc config SysMain start= auto & sc start SysMain & exit /b 0"),
        ("deb12", @"reg delete ""HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced"" /v DisableThumbnailCache /f"),
        ("lat2", "fsutil behavior set memoryusage 1 && fsutil behavior set disablelastaccess 2"),
        ("lat5", "fsutil behavior set disable8dot3 2"),
        ("gm2", @"reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile\Tasks\Games"" /v ""Scheduling Category"" /t REG_SZ /d Medium /f"),
        ("gm3", @"reg delete ""HKCU\System\GameConfigStore"" /v GameDVR_FSEBehavior /f"),
        ("gm4", @"reg delete ""HKCU\System\GameConfigStore"" /v GameDVR_DXGIHonorFSEWindowsCompatible /f 2>nul & reg delete ""HKCU\System\GameConfigStore"" /v GameDVR_FSEBehaviorMode /f 2>nul & exit /b 0"),
        ("gm5", @"reg delete ""HKCU\Software\Microsoft\Windows\DWM"" /v Flush /f"),
        ("gm6", @"reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile\Tasks\Games"" /v Priority /t REG_DWORD /d 2 /f && reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile\Tasks\Games"" /v ""SFIO Priority"" /t REG_SZ /d Normal /f"),
        ("stor1", @"PS:Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Enum\PCI' -EA SilentlyContinue | Get-ChildItem -EA SilentlyContinue | ForEach-Object { $p=Get-ItemProperty $_.PSPath -EA SilentlyContinue; if($p.Class -match 'SCSIAdapter|HDC'){ $msi=Join-Path $_.PSPath 'Device Parameters\Interrupt Management\MessageSignaledInterruptProperties'; $s = (Get-ItemProperty $msi -EA SilentlyContinue).VoidtunePrevMSI; if ($null -ne $s) { if ($s -eq 2) { Remove-ItemProperty $msi -Name MSISupported -EA SilentlyContinue } else { Set-ItemProperty $msi MSISupported $s -EA SilentlyContinue }; Remove-ItemProperty $msi -Name VoidtunePrevMSI -EA SilentlyContinue } } }"),
        ("stor2", @"PS:Get-WmiObject Win32_DiskDrive -EA SilentlyContinue | ForEach-Object { $id=$_.PNPDeviceID; $k=""HKLM:\SYSTEM\CurrentControlSet\Enum\$id\Device Parameters\Disk""; $s = (Get-ItemProperty $k -EA SilentlyContinue).VoidtunePrevWriteCache; if ($null -ne $s) { if ($s -eq 2) { Remove-ItemProperty $k -Name UserWriteCacheSetting -EA SilentlyContinue } else { Set-ItemProperty $k UserWriteCacheSetting $s -EA SilentlyContinue }; Remove-ItemProperty $k -Name VoidtunePrevWriteCache -EA SilentlyContinue } }"),
        ("stor4", "fsutil behavior set disableencryption 0"),
        ("stor5", "fsutil behavior set mftzone 1"),
        ("stor6", "fsutil usn createjournal m=0x2000000 a=0x800000 C:"),
        ("aud2", @"reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile\Tasks\Audio"" /v ""Scheduling Category"" /t REG_SZ /d Medium /f && reg add ""HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Multimedia\SystemProfile\Tasks\Audio"" /v ""SFIO Priority"" /t REG_SZ /d Normal /f"),
    };

    /// <param name="exec">Runs a command and returns whether it succeeded.</param>
    public static async Task RunAsync(Func<string, Task<bool>> exec)
    {
        await Task.Run(RepairKnownDamage);
        await RevertRemovedTweaks(AppSettingsStore.AppliedTweaks.ToHashSet(), exec);
    }

    // SIMPLIFICATION: one attempt per tweak. The engine drops unknown IDs from the applied list right
    // after this, so a failed command is reported but not retried. Persist failed IDs if that matters.
    internal static async Task RevertRemovedTweaks(IReadOnlySet<string> applied, Func<string, Task<bool>> exec)
    {
        int reverted = 0;
        var failed = new List<string>();
        foreach (var (id, cmd) in RemovedTweakReverts)
        {
            if (!applied.Contains(id)) continue;
            bool ok;
            try { ok = await exec(cmd); } catch { ok = false; }
            if (ok) reverted++; else failed.Add(id);
        }
        if (reverted > 0)
            RepairsDone.Add($"Undid {reverted} tweak(s) that were removed from VOIDTUNE because they had no proven benefit. " +
                            "Restart to finish.");
        if (failed.Count > 0)
            RepairsDone.Add($"Could not undo these removed tweaks: {string.Join(", ", failed)}.");
    }

    private static void RepairKnownDamage()
    {
        RepairTurboClamp();
        RepairHungAppAutoKill();
        RepairProcessorRangeClamps();
        RepairRemovedTweakLeftovers();
        RepairShellPriorities();
        RepairPinnedBalancedMinState();
    }

    /// <summary>
    /// ix1/ix3 (removed 0.8.18) wrote ValueMax=0 / ValueMin=100 onto the machine-wide
    /// PERFBOOSTMODE definition, clamping CPU turbo boost off across every power plan.
    /// Those exact values at that exact key are our damage signature — no stock Windows
    /// install has them, and deleting them restores the Windows-default range either way.
    /// </summary>
    private static void RepairTurboClamp()
    {
        try
        {
            using var key = Registry.LocalMachine.OpenSubKey(BoostModeDefKey, writable: true);
            if (key is null) return;

            bool repaired = false;
            if (key.GetValue("ValueMax") is int max && max == 0)
            {
                key.DeleteValue("ValueMax", throwOnMissingValue: false);
                repaired = true;
            }
            if (key.GetValue("ValueMin") is int min && min == 100)
            {
                key.DeleteValue("ValueMin", throwOnMissingValue: false);
                repaired = true;
            }
            if (repaired)
                RepairsDone.Add("Removed a leftover from an older VOIDTUNE version that was clamping CPU turbo boost off — " +
                                "your CPU can boost normally again (fully applies after the next reboot).");
        }
        catch { /* repair is best-effort; never block startup */ }
    }

    /// <summary>
    /// Pre-0.8.18 ux1 set HungAppTimeout=2000 + AutoEndTasks=1, which made Windows auto-kill
    /// Explorer during routine 2-second stalls. Only repaired when the ux1 tweak is recorded
    /// as applied — this exact value pair can also be set intentionally by other tools, and we
    /// only clean up our own writes.
    /// </summary>
    private static void RepairHungAppAutoKill()
    {
        try
        {
            if (!AppSettingsStore.AppliedTweaks.Contains("ux1")) return;

            using var key = Registry.CurrentUser.OpenSubKey(@"Control Panel\Desktop", writable: true);
            if (key is null) return;

            bool hadAutoEnd = string.Equals(key.GetValue("AutoEndTasks") as string, "1", StringComparison.Ordinal);
            if (!hadAutoEnd) return;

            key.DeleteValue("AutoEndTasks", throwOnMissingValue: false);
            key.DeleteValue("HungAppTimeout", throwOnMissingValue: false);
            RepairsDone.Add("Removed the aggressive hung-app auto-kill setting from an older VOIDTUNE version — " +
                            "this was causing Explorer to randomly restart.");
        }
        catch { /* best-effort */ }
    }

    /// <summary>
    /// ZENITH.bat, this project's batch-script predecessor, wrote ValueMin=100 onto the
    /// machine-wide "Minimum processor state" definition and ValueMax=0 onto "Core parking min
    /// cores". Every plan inherits those ranges, so no plan could clock down at idle and
    /// powercfg rejected any other value. Stock range for both is 0-100.
    /// </summary>
    private static void RepairProcessorRangeClamps()
    {
        try
        {
            bool repaired = false;
            using (var k = Registry.LocalMachine.OpenSubKey(MinStateDefKey, writable: true))
            {
                if (k?.GetValue("ValueMin") is int min && min == 100) { k.SetValue("ValueMin", 0, RegistryValueKind.DWord); repaired = true; }
            }
            using (var k = Registry.LocalMachine.OpenSubKey(MinCoresDefKey, writable: true))
            {
                if (k?.GetValue("ValueMax") is int max && max == 0) { k.SetValue("ValueMax", 100, RegistryValueKind.DWord); repaired = true; }
            }
            if (repaired)
                RepairsDone.Add("Restored the allowed range of the minimum processor state and core parking settings, " +
                                "which an old ZENITH script had locked for every power plan.");
        }
        catch { /* best-effort */ }
    }

    /// <summary>Deletes values of tweaks removed in 0.8.21 when they still hold exactly what VOIDTUNE wrote.</summary>
    private static void RepairRemovedTweakLeftovers()
    {
        int removed = 0;
        foreach (var (hive, keyPath, name, data) in RemovedTweakValues)
        {
            try
            {
                using var root = RegistryKey.OpenBaseKey(hive, RegistryView.Default);
                using var k = root.OpenSubKey(keyPath, writable: true);
                if (k?.GetValue(name) is int cur && cur == data)
                {
                    k.DeleteValue(name, throwOnMissingValue: false);
                    removed++;
                }
            }
            catch { /* best-effort */ }
        }
        if (removed > 0)
            RepairsDone.Add($"Removed {removed} leftover value(s) from tweaks that were taken out of VOIDTUNE in 0.8.21.");
    }

    /// <summary>
    /// Pre-0.8.22 slim59 set Idle CPU and Very Low I/O priority on sihost, ctfmon and fontdrvhost,
    /// which starved the shell and text input under load. 1/1 is our exact signature.
    /// </summary>
    private static void RepairShellPriorities()
    {
        int repaired = 0;
        foreach (string exe in new[] { "sihost.exe", "ctfmon.exe", "fontdrvhost.exe" })
        {
            try
            {
                string path = $@"{Ifeo}\{exe}\PerfOptions";
                using (var k = Registry.LocalMachine.OpenSubKey(path, writable: true))
                {
                    if (k is null || k.GetValue("CpuPriorityClass") is not int cpu || cpu != 1) continue;
                    k.DeleteValue("CpuPriorityClass", throwOnMissingValue: false);
                    if (k.GetValue("IoPriority") is int io && io == 1) k.DeleteValue("IoPriority", throwOnMissingValue: false);
                    repaired++;
                    if (k.ValueCount > 0 || k.SubKeyCount > 0) continue;
                }
                Registry.LocalMachine.DeleteSubKey(path, throwOnMissingSubKey: false);
            }
            catch { /* best-effort */ }
        }
        if (repaired > 0)
            RepairsDone.Add("Restored normal priority for the Windows shell and text input processes (an older " +
                            "\"De-prioritize Background Processes\" tweak could make the desktop lag under load). Sign out to apply.");
    }

    /// <summary>
    /// pow7 (removed 0.8.22) wrote PROCTHROTTLEMIN 100 into the active plan, usually Balanced.
    /// Balanced never ships with 100, so when pow7 is still recorded and Balanced's AC value is
    /// 100, it goes back to 5, the value Balanced uses on DC.
    /// </summary>
    private static void RepairPinnedBalancedMinState()
    {
        try
        {
            if (!AppSettingsStore.AppliedTweaks.Contains("pow7")) return;
            using var k = Registry.LocalMachine.OpenSubKey(
                $@"SYSTEM\CurrentControlSet\Control\Power\User\PowerSchemes\{BalancedGuid}\54533251-82be-4824-96c1-47b60b740d00\893dee8e-2bef-41e0-89c6-b55d0929964c");
            if (k?.GetValue("ACSettingIndex") is not int ac || ac != 100) return;

            if (Powercfg($"-setacvalueindex {BalancedGuid} SUB_PROCESSOR PROCTHROTTLEMIN 5") != 0) return;
            Powercfg("-setactive scheme_current");   // re-applies the active plan's values
            RepairsDone.Add("Balanced power plan: minimum processor state set back to 5% (the removed " +
                            "\"CPU 100% Min/Max\" tweak kept the CPU at full clocks even at idle).");
        }
        catch { /* best-effort */ }
    }

    private static int Powercfg(string args)
    {
        using var p = Process.Start(new ProcessStartInfo("powercfg", args)
        {
            CreateNoWindow = true,
            UseShellExecute = false,
        });
        if (p is null) return -1;
        if (!p.WaitForExit(10_000)) { try { p.Kill(); } catch { } return -1; }
        return p.ExitCode;
    }
}
