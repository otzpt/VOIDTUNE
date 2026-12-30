using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using VOIDTUNE.WinUI.Models;

namespace VOIDTUNE.WinUI.Services;

/// <summary>Progress update for a running apply/revert, surfaced to the UI progress dialog.</summary>
public readonly record struct TweakProgress(string Phase, int Done, int Total);

/// <summary>App-wide tweak state: the catalog, applied tracking, apply/revert, persistence.</summary>
public sealed class TweakEngine
{
    public static TweakEngine Instance { get; } = new();

    public ObservableCollection<Tweak> Tweaks { get; } = new();

    public event Action<string>? Log;

    /// <summary>
    /// Cap on how many tweak commands run at once. Each command spawns a process and
    /// spends most of its time waiting on it, so a degree above the core count still
    /// helps, but we keep it bounded so a full apply doesn't launch dozens of
    /// cmd.exe/powershell.exe instances simultaneously.
    /// </summary>
    private static readonly int MaxParallel = Math.Clamp(Environment.ProcessorCount, 4, 12);

    private TweakEngine()
    {
        // Lightweight: just load the catalog + custom tweaks. The heavy live-state
        // reconciliation (a registry read per tweak) runs in InitializeAsync so the
        // startup loading screen can show progress instead of freezing the UI thread.
        foreach (var t in TweakCatalog.All) Tweaks.Add(t);
        foreach (var c in AppSettingsStore.CustomTweaks) Tweaks.Add(FromModel(c));
    }

    private bool _initialized;

    /// <summary>
    /// Reconciles every tweak's applied-state against the live system on a background thread,
    /// then resumes the auto-game-boost watcher. Safe to call more than once (no-op after the
    /// first). Awaited by the startup loading screen. Runs before any page binds, so mutating
    /// the tweaks' observable state off the UI thread here has no cross-thread listeners.
    /// </summary>
    public async Task InitializeAsync()
    {
        if (_initialized) return;
        _initialized = true;
        // Recall repair runs FIRST — it removes damage signatures left by tweaks older versions
        // shipped and later recalled, before state reconciliation reads the registry.
        // Live state beats the exit code: reg delete fails when the value is already gone.
        try { await RecallRepairService.RunAsync(async cmd => { bool ok = (await CommandRunner.ExecAsync(cmd)).Ok; return TweakVerifier.Verify(cmd) ?? ok; }); } catch { /* best-effort */ }
        try { await Task.Run(LoadState); } catch { /* corrupt reg / access — keep saved state */ }
        try { if (AppSettingsStore.AutoGameBoost || AppSettingsStore.GameTimePowerPlan) GameWatcherService.Start(); } catch { /* never block startup */ }

        foreach (string repair in RecallRepairService.RepairsDone)
            Log?.Invoke("Startup repair: " + repair);
    }

    /// <summary>Lets engines (game watcher etc.) write into the live DevTools log.</summary>
    public void EmitLog(string line) => Log?.Invoke(line);

    /// <summary>Adds a Tweak Lab creation to the catalog and persists it to settings.json.</summary>
    public void AddCustomTweak(Tweak t)
    {
        Tweaks.Add(t);
        AppSettingsStore.AddCustomTweak(new AppSettingsStore.CustomTweakModel
        {
            Id = t.Id,
            Name = t.Name,
            Category = t.Category,
            Tier = (int)t.Tier,
            Description = t.Description,
            ApplyCmd = t.ApplyCmd,
            RevertCmd = t.RevertCmd,
        });
    }

    private static Tweak FromModel(AppSettingsStore.CustomTweakModel c) => new()
    {
        Id = c.Id,
        Name = c.Name,
        Category = string.IsNullOrWhiteSpace(c.Category) ? "Custom" : c.Category,
        Tier = (TweakTier)c.Tier,
        Description = string.IsNullOrWhiteSpace(c.Description) ? "Custom tweak built in DevTools." : c.Description,
        ApplyCmd = c.ApplyCmd,
        RevertCmd = c.RevertCmd,
    };

    public int AppliedCount => Tweaks.Count(t => t.Applied);

    /// <summary>Tweaks a user can toggle, leaving out the Restore page's one-shot reset actions.</summary>
    public int ToggleableCount => Tweaks.Count(t => !t.IsResetAction);

    /// <summary>The failed tweaks (with their raw command output) from the most recent ApplyAsync
    /// call, so the UI can show exactly what went wrong instead of just a count.</summary>
    public IReadOnlyList<(Tweak Tweak, string Output)> LastApplyFailures { get; private set; } = Array.Empty<(Tweak, string)>();

    /// <summary>Path to the log file written for the most recent apply, if anything failed ("" otherwise).</summary>
    public string LastApplyLogPath { get; private set; } = "";

    public IEnumerable<string> Categories =>
        Tweaks.Select(t => t.Category).Distinct();

    /// <summary>Apply a set of tweaks. Returns (ok, failed). Creates a registry backup first.</summary>
    public async Task<(int ok, int fail)> ApplyAsync(IEnumerable<Tweak> tweaks, IProgress<TweakProgress>? progress = null, bool backup = true)
    {
        var list = tweaks as IList<Tweak> ?? new List<Tweak>(tweaks);
        if (list.Count == 0) return (0, 0);

        // Bulk applies snapshot the registry first; single toggles skip it (kept snappy).
        var keys = list.SelectMany(t => TweakVerifier.RegistryKeys(t.ApplyCmd)).ToList();
        if (backup)
        {
            // Total == 0 tells the dialog to show an indeterminate bar for the backup phase.
            progress?.Report(new TweakProgress("Creating registry backup…", 0, 0));
            string b = await BackupService.CreateAsync("apply", keys);
            if (!string.IsNullOrEmpty(b)) Log?.Invoke($"Registry backup: {b}");
        }
        else if (keys.Count > 0)
        {
            await BackupService.CreateAsync("toggle", keys, includeBaseKeys: false);
            BackupService.Prune("toggle", keep: 20);
        }

        // The commands are independent registry/power writes, so run them concurrently
        // (bounded) instead of one process at a time. The body only writes to its own
        // slot here; UI-bound state (Applied) is updated below, back on the caller's
        // thread, so we never raise PropertyChanged from a worker thread.
        var results = await RunBatchAsync(list, t => t.ApplyCmd, progress, "Applying");

        // Layer 1: live system state decides whenever it can be read, in both directions. Exit
        // codes lie both ways: netsh/sc/reg can fail benignly, and "& exit /b 0" hides real failures.
        // No awaits in this pass, so a run of failures can't add sequential latency here.
        var outcome = new Dictionary<Tweak, (bool Ok, bool ExitOk, string Output)>();
        var fallbackCmd = new Dictionary<Tweak, string>();
        foreach (var (t, success, output) in results)
        {
            bool applied = TweakVerifier.IsApplied(t) ?? success;
            if (!applied)
            {
                string fb = !string.IsNullOrEmpty(t.FallbackCmd) ? t.FallbackCmd : FallbackSynth.ForCommand(t.ApplyCmd);
                if (!string.IsNullOrEmpty(fb)) { fallbackCmd[t] = fb; continue; }
            }
            outcome[t] = (applied, success, output);
        }

        // Layer 2 — second method: the tweak's explicit FallbackCmd, or (for service tweaks) a
        // synthesized registry equivalent of its sc-config calls — SCM blocks the live change on
        // some systems while the registry Start value still converges at reboot. Every fallback
        // runs CONCURRENTLY here (same bounded batch as layer 1), not one at a time in a blocking
        // loop — with 175+ tweaks, a handful of legitimate failures used to add many seconds of
        // dead time at the tail of every apply while each retried sequentially, one process spawn
        // at a time (PowerShell alone costs 300ms-1s+ to start).
        if (fallbackCmd.Count > 0)
        {
            var retryList = fallbackCmd.Keys.ToList();
            var fbResults = await RunBatchAsync(retryList, t => fallbackCmd[t], progress, "Retrying");
            foreach (var (t, fbSuccess, fbOutput) in fbResults)
            {
                Log?.Invoke($"  retrying via fallback: {t.Name}");
                bool applied = TweakVerifier.IsApplied(t) ?? fbSuccess;
                outcome[t] = (applied, fbSuccess, fbOutput);
            }
        }

        int ok = 0, fail = 0;
        var failures = new List<(Tweak, string)>();
        var logEntries = new List<(Tweak, bool, string)>();
        foreach (var t in list)
        {
            if (!outcome.TryGetValue(t, out var o)) continue;
            Log?.Invoke($"Applying: {t.Name}");
            if (o.Ok)
            {
                t.Applied = !t.IsResetAction; ok++;
                Log?.Invoke(o.ExitOk ? $"  OK  {t.Name}" : $"  OK (verified)  {t.Name}");
                logEntries.Add((t, true, o.Output));
            }
            else
            {
                fail++;
                Log?.Invoke($"  FAILED  {t.Name}: {FirstLine(o.Output)}");
                failures.Add((t, o.Output));
                logEntries.Add((t, false, o.Output));
            }
        }
        // A reset undoes other tweaks, so re-read their live state instead of leaving them marked.
        // SIMPLIFICATION: tweaks the verifier can't read (powercfg, netsh, PowerShell) keep their
        // flag. Fixing those needs a per-reset list of the tweak IDs it undoes.
        if (list.Any(t => t.IsResetAction && outcome.TryGetValue(t, out var r) && r.Ok))
            Reconcile(t => t.Applied);

        LastApplyFailures = failures;
        LastApplyLogPath = fail > 0 ? ApplyLogService.WriteLog("apply", logEntries) : "";
        SaveState();
        return (ok, fail);
    }

    /// <summary>Revert a set of tweaks.</summary>
    public async Task<(int ok, int fail)> RevertAsync(IEnumerable<Tweak> tweaks, IProgress<TweakProgress>? progress = null)
    {
        var list = tweaks as IList<Tweak> ?? new List<Tweak>(tweaks);
        if (list.Count == 0) return (0, 0);

        // Only tweaks with a revert command spawn a process; run those concurrently.
        var withCmd = list.Where(t => !string.IsNullOrEmpty(t.RevertCmd)).ToList();
        var results = await RunBatchAsync(withCmd, t => t.RevertCmd, progress, "Reverting");

        // Same outcome-based fallback as apply: verified-gone beats a lying exit code. No awaits
        // in this pass — see ApplyAsync for why (a run of failures must not add sequential delay).
        var reverted = new HashSet<Tweak>();
        var fallbackCmd = new Dictionary<Tweak, string>();
        foreach (var (t, success, output) in results)
        {
            bool ok = TweakVerifier.Verify(t.RevertCmd) ?? success;
            if (ok) { reverted.Add(t); continue; }

            // Same second-method safety net as apply — a revert that silently fails is worse
            // than an apply that fails, because the user believes they're back to stock.
            string fb = FallbackSynth.ForCommand(t.RevertCmd);
            if (!string.IsNullOrEmpty(fb)) fallbackCmd[t] = fb;
        }

        // Every fallback runs concurrently (bounded), same reasoning as ApplyAsync — one at a
        // time in a blocking loop was the actual source of the "extreme lag" field report.
        if (fallbackCmd.Count > 0)
        {
            var retryList = fallbackCmd.Keys.ToList();
            var fbResults = await RunBatchAsync(retryList, t => fallbackCmd[t], progress, "Retrying");
            foreach (var (t, fbSuccess, _) in fbResults)
            {
                Log?.Invoke($"  retrying revert via fallback: {t.Name}");
                if (TweakVerifier.Verify(t.RevertCmd) ?? fbSuccess) reverted.Add(t);
            }
        }

        int ok2 = 0, fail = 0;
        foreach (var (t, _, output) in results)
        {
            Log?.Invoke($"Reverting: {t.Name}");
            if (reverted.Contains(t)) ok2++; else { fail++; Log?.Invoke($"  FAILED  {t.Name}: {FirstLine(output)}"); }
        }
        // A failed revert stays applied, so it remains visible and can be retried.
        var stillApplied = results.Select(r => r.Tweak).Where(t => !reverted.Contains(t)).ToHashSet();
        foreach (var t in list.Where(t => !stillApplied.Contains(t))) { t.Applied = false; t.Selected = false; }
        SaveState();
        return (ok2, fail);
    }

    /// <summary>
    /// Runs <paramref name="cmd"/> for each tweak concurrently (bounded by <see cref="MaxParallel"/>)
    /// and returns the per-tweak outcomes in the original order. Command execution happens on
    /// worker threads; no tweak state is mutated here so callers can update UI-bound properties
    /// on their own thread once this completes.
    /// </summary>
    private static async Task<(Tweak Tweak, bool Ok, string Output)[]> RunBatchAsync(
        IList<Tweak> list, Func<Tweak, string> cmd, IProgress<TweakProgress>? progress, string phase)
    {
        var results = new (Tweak Tweak, bool Ok, string Output)[list.Count];
        int done = 0;
        progress?.Report(new TweakProgress(phase, 0, list.Count));
        await Parallel.ForEachAsync(
            Enumerable.Range(0, list.Count),
            new ParallelOptions { MaxDegreeOfParallelism = MaxParallel },
            async (i, _) =>
            {
                var r = await CommandRunner.ExecAsync(cmd(list[i]));
                results[i] = (list[i], r.Ok, r.Output);
                progress?.Report(new TweakProgress(phase, Interlocked.Increment(ref done), list.Count));
            });
        return results;
    }

    public Task<(int ok, int fail)> ApplyTierAsync(TweakTier maxTier)
        => ApplyAsync(Tweaks.Where(t => (int)t.Tier <= (int)maxTier && !t.IsResetAction));

    public Task<(int ok, int fail)> RevertAllAsync()
        => RevertAsync(Tweaks.Where(t => t.Applied).ToList());

    /// <summary>
    /// Reconciles applied-tweak state at startup: the actual system state wins (so tweaks already
    /// applied by another optimizer, an older VOIDTUNE, or a fresh install are detected), and the
    /// saved settings.json is the fallback for tweaks we can't verify (services / powercfg / PS).
    /// </summary>
    private void LoadState()
    {
        try
        {
            var saved = AppSettingsStore.AppliedTweaks.ToHashSet();
            Reconcile(t => saved.Contains(t.Id));
            SaveState();   // persist the reconciled truth
        }
        catch { /* ignore */ }
    }

    /// <summary>Sets every tweak's Applied flag from live state; <paramref name="fallback"/>
    /// decides the ones the verifier can't read.</summary>
    private void Reconcile(Func<Tweak, bool> fallback)
    {
        foreach (var t in Tweaks)
            t.Applied = !t.IsResetAction && (TweakVerifier.IsApplied(t) ?? fallback(t));
    }

    /// <summary>Persists applied-tweak state to settings.json so toggles survive a restart.</summary>
    public void SaveState() =>
        AppSettingsStore.SetAppliedTweaks(Tweaks.Where(t => t.Applied).Select(t => t.Id));

    private static string FirstLine(string s)
        => string.IsNullOrEmpty(s) ? "" : s.Split('\n')[0];
}
