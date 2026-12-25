using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ServiceProcess;
using System.Threading.Tasks;
using VOIDTUNE.WinUI.Models;

namespace VOIDTUNE.WinUI.Services;

/// <summary>Curated Windows service manager. Status via ServiceController (locale-independent); actions via sc.exe.</summary>
public sealed class ServiceManager
{
    public ObservableCollection<ServiceItem> Services { get; } = new();

    // Bound on concurrent sc.exe processes when applying a whole profile at once.
    private static readonly int MaxParallel = Math.Clamp(Environment.ProcessorCount, 4, 12);

    private static readonly (string Name, string Desc)[] Catalog =
    {
        ("DiagTrack",          "Windows Telemetry — safe to disable"),
        ("dmwappushservice",   "WAP Push Routing — telemetry relay"),
        ("SysMain",            "Superfetch: app preloading and memory management"),
        ("WSearch",            "Windows Search indexing — heavy on HDD"),
        ("Spooler",            "Print Spooler — disable if no printer"),
        ("RemoteRegistry",     "Remote Registry — security risk"),
        ("Fax",                "Fax service — rarely used"),
        ("MapsBroker",         "Offline Maps — unused on most PCs"),
        ("WMPNetworkSvc",      "Windows Media Player sharing"),
        ("bthserv",            "Bluetooth — disable if no BT devices"),
        ("DoSvc",              "Delivery Optimization — P2P update relay"),
        ("XblAuthManager",     "Xbox Live Authentication"),
        ("XblGameSave",        "Xbox Game Save sync"),
        ("XboxNetApiSvc",      "Xbox Network API"),
        ("XboxGipSvc",         "Xbox Accessory Management — no Xbox pad needed"),
        ("WbioSrvc",           "Windows Biometric — disable if no reader"),
        ("TabletInputService", "Touch Keyboard / Handwriting — desktop unused"),
        ("lfsvc",              "Geolocation — disable if you don't use location"),
        ("AJRouter",           "AllJoyn Router — IoT bridge, rarely used"),
        ("SEMgrSvc",           "Payments & NFC manager — usually idle"),
        ("SensorService",      "Sensor aggregator — desktop has no sensors"),
        ("RetailDemo",         "Retail Demo Mode — store kiosks only"),
        ("W32Time",            "Time sync — safe to disable when offline"),
        ("PcaSvc",             "Program Compatibility Assistant — background"),
        ("CDPSvc",             "Connected Devices Platform — chatty background"),
        ("DPS",                "Diagnostic Policy — spawns WdiServiceHost"),
        ("WerSvc",             "Error Reporting — WerFault background work"),
        ("TrkWks",             "Distributed Link Tracking — rarely needed"),
        ("SSDPSRV",            "SSDP Discovery — only for DLNA/UPnP"),
        ("upnphost",           "UPnP Device Host — only for media sharing"),
        ("SCardSvr",           "Smart Card — disable if no reader"),
        ("stisvc",             "Image Acquisition — only for scanners"),
        ("PhoneSvc",           "Phone Service — call integration, idle"),
        ("icssvc",             "Mobile Hotspot — disable if unused"),
        ("wisvc",              "Windows Insider — not on stable channel"),
        ("SharedAccess",       "Internet Connection Sharing — rarely used"),
        ("wuauserv",           "Windows Update — disable with caution"),
    };

    private static readonly string[] GamingDisable =
    {
        "DiagTrack", "dmwappushservice", "WSearch",
        "XblAuthManager", "XblGameSave", "XboxNetApiSvc", "XboxGipSvc",
        "MapsBroker", "WMPNetworkSvc", "Fax", "DoSvc", "WbioSrvc",
        "TabletInputService", "lfsvc", "AJRouter", "SEMgrSvc",
        "SensorService", "RetailDemo", "PcaSvc", "CDPSvc",
        "WerSvc", "TrkWks", "SSDPSRV", "upnphost", "SCardSvr",
        "stisvc", "PhoneSvc", "icssvc", "wisvc", "SharedAccess",
    };

    public ServiceManager()
    {
        foreach (var (name, desc) in Catalog)
            Services.Add(new ServiceItem { Name = name, Description = desc });
    }

    public void Refresh()
    {
        foreach (var s in Services)
        {
            try
            {
                using var sc = new ServiceController(s.Name);
                var status = sc.Status;
                ServiceStartMode mode;
                try { mode = sc.StartType; } catch { mode = ServiceStartMode.Manual; }
                bool running = status is ServiceControllerStatus.Running or ServiceControllerStatus.StartPending;

                // Show the START TYPE (what "disable" actually changes), not just the run state.
                // A service set to Disabled can still be running until it's stopped / rebooted —
                // surface that instead of a misleading "RUNNING".
                if (mode == ServiceStartMode.Disabled)
                {
                    s.Status = running ? "DISABLED · RUNNING" : "DISABLED";
                    s.StatusHex = running ? "#F59E0B" : "#22C55E";   // amber = will stop on reboot; green = off
                }
                else
                {
                    s.Status = running ? "RUNNING" : "STOPPED";
                    s.StatusHex = running ? "#F59E0B" : "#9a93a8";
                }
            }
            catch
            {
                s.Status = "N/A";
                s.StatusHex = "#3A3A3A";
            }
        }
    }

    public async Task SetAsync(string name, bool enable)
    {
        // Set the start type with sc.exe (reliable), then change the run state via
        // ServiceController so we can WAIT for it to actually stop/start before refreshing —
        // sc.exe's stop/start return immediately, which is why the UI showed stale state.
        await CommandRunner.ExecAsync($"sc config {name} start= {(enable ? "demand" : "disabled")} & exit /b 0");
        await Task.Run(() => ChangeRunState(name, enable));
        Refresh();
    }

    private static void ChangeRunState(string name, bool enable)
    {
        try
        {
            using var sc = new ServiceController(name);
            sc.Refresh();
            if (enable)
            {
                if (sc.Status == ServiceControllerStatus.Stopped)
                {
                    sc.Start();
                    sc.WaitForStatus(ServiceControllerStatus.Running, TimeSpan.FromSeconds(10));
                }
            }
            else if (sc.CanStop && sc.Status != ServiceControllerStatus.Stopped)
            {
                sc.Stop();
                sc.WaitForStatus(ServiceControllerStatus.Stopped, TimeSpan.FromSeconds(10));
            }
        }
        catch
        {
            // Some services refuse to stop (dependents, protected, or "cannot accept control").
            // The start-type change still took effect, so it won't run after the next reboot —
            // Refresh() will show "DISABLED · RUNNING" to make that state honest.
        }
    }

    public async Task ApplyGamingProfileAsync()
    {
        // Each service is independent, so disable + stop them concurrently instead of waiting
        // on ~30 sc.exe processes one after another. ChangeRunState waits for each to stop.
        await Parallel.ForEachAsync(GamingDisable, new ParallelOptions { MaxDegreeOfParallelism = MaxParallel },
            async (name, _) =>
            {
                await CommandRunner.ExecAsync($"sc config {name} start= disabled & exit /b 0");
                await Task.Run(() => ChangeRunState(name, false));
            });
        Refresh();
    }

    public async Task ApplyNormalProfileAsync()
    {
        // Must cover every entry in GamingDisable. Start types mirror each service's RevertCmd
        // in TweakCatalog, except dmwappushservice, whose demand value is an assumption.
        var restore = new Dictionary<string, string>
        {
            ["SysMain"] = "auto", ["WSearch"] = "auto", ["bthserv"] = "auto",
            ["Spooler"] = "auto", ["DoSvc"] = "demand", ["wuauserv"] = "demand",
            ["TabletInputService"] = "demand", ["lfsvc"] = "demand", ["AJRouter"] = "demand",
            ["SEMgrSvc"] = "demand", ["SensorService"] = "demand", ["PcaSvc"] = "auto",
            ["CDPSvc"] = "auto", ["DPS"] = "auto", ["W32Time"] = "demand",
            ["DiagTrack"] = "auto", ["dmwappushservice"] = "demand",
            ["XblAuthManager"] = "demand", ["XblGameSave"] = "demand",
            ["XboxNetApiSvc"] = "demand", ["XboxGipSvc"] = "demand",
            ["MapsBroker"] = "demand", ["WMPNetworkSvc"] = "demand", ["Fax"] = "demand",
            ["WbioSrvc"] = "demand", ["RetailDemo"] = "demand", ["WerSvc"] = "demand",
            ["TrkWks"] = "auto", ["SSDPSRV"] = "demand", ["upnphost"] = "demand",
            ["SCardSvr"] = "demand", ["stisvc"] = "demand", ["PhoneSvc"] = "demand",
            ["icssvc"] = "demand", ["wisvc"] = "demand", ["SharedAccess"] = "demand",
        };
        await Parallel.ForEachAsync(restore, new ParallelOptions { MaxDegreeOfParallelism = MaxParallel },
            async (kv, _) =>
            {
                await CommandRunner.ExecAsync($"sc config {kv.Key} start= {kv.Value} & exit /b 0");
                // Demand-start services stay stopped until Windows triggers them.
                if (kv.Value == "auto") await Task.Run(() => ChangeRunState(kv.Key, true));
            });
        Refresh();
    }
}
