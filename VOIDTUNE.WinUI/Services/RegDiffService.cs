using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using Microsoft.Win32;
using VOIDTUNE.WinUI.Models;

namespace VOIDTUNE.WinUI.Services;

/// <summary>
/// DevTools Reg Diff: snapshot a registry subtree, change something (apply a tweak, flip a
/// Windows setting), snapshot again, and see exactly which values changed. Read-only —
/// it never writes to the registry.
/// </summary>
public static class RegDiffService
{
    /// <summary>Snapshot cap: a scope like HKLM\SOFTWARE would produce millions of values
    /// and lock the UI for minutes. Past this we abort and ask for a narrower scope.</summary>
    private const int MaxEntries = 400_000;

    /// <summary>Walks the subtree under <paramref name="root"/> (e.g. "HKCU\Software\Microsoft")
    /// into a value map: "subkey||valueName" → "KIND:data".</summary>
    public static Task<Dictionary<string, string>> SnapshotAsync(string root) => Task.Run(() =>
    {
        var (hive, subPath) = ParseRoot(root);
        var map = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        using var baseKey = RegistryKey.OpenBaseKey(hive, RegistryView.Default);
        using var start = subPath.Length == 0 ? baseKey : baseKey.OpenSubKey(subPath);
        if (start is null) throw new InvalidOperationException("Key not found: " + root);

        var stack = new Stack<(RegistryKey Key, string Path)>();
        stack.Push((start, ""));

        while (stack.Count > 0)
        {
            var (key, path) = stack.Pop();
            try
            {
                foreach (string name in key.GetValueNames())
                {
                    map[path + "||" + name] = FormatValue(key, name);
                    if (map.Count > MaxEntries)
                        throw new InvalidOperationException(
                            $"Scope too large (>{MaxEntries:N0} values) — narrow it, e.g. a specific subkey.");
                }
                foreach (string child in key.GetSubKeyNames())
                {
                    RegistryKey? sub = null;
                    try { sub = key.OpenSubKey(child); } catch { /* access denied — skip */ }
                    if (sub != null) stack.Push((sub, path.Length == 0 ? child : path + "\\" + child));
                }
            }
            catch (InvalidOperationException) { throw; }
            catch { /* access denied on this key — skip it */ }
            finally
            {
                // child keys were opened by us; the start key is disposed by its using block
                if (!ReferenceEquals(key, start)) key.Dispose();
            }
        }
        return map;
    });

    /// <summary>Compares two snapshots; returns changed → added → removed, capped for display.</summary>
    public static List<DiffRow> Diff(Dictionary<string, string> before, Dictionary<string, string> after, int cap = 600)
    {
        var rows = new List<DiffRow>();

        foreach (var (k, newVal) in after)
        {
            if (before.TryGetValue(k, out var oldVal))
            {
                if (!string.Equals(oldVal, newVal, StringComparison.Ordinal))
                    rows.Add(Row("CHANGED", "#F59E0B", k, $"{oldVal}  →  {newVal}"));
            }
            else
            {
                rows.Add(Row("ADDED", "#22C55E", k, newVal));
            }
        }
        foreach (var (k, oldVal) in before)
            if (!after.ContainsKey(k))
                rows.Add(Row("REMOVED", "#EF4444", k, oldVal));

        return rows
            .OrderBy(r => r.Change switch { "CHANGED" => 0, "ADDED" => 1, _ => 2 })
            .ThenBy(r => r.Key, StringComparer.OrdinalIgnoreCase)
            .Take(cap)
            .ToList();
    }

    /// <summary>
    /// Renders diff rows as one line of reg add commands for a Tweak Lab command block. Rows that
    /// can't be written safely, or don't fit in one cmd line, are left out and counted.
    /// </summary>
    public static (string Commands, int Skipped) ToCommands(IEnumerable<DiffRow> rows, string root)
    {
        const int maxLength = 8000;   // cmd.exe rejects a command line over 8191 characters
        var sb = new StringBuilder();
        int skipped = 0;
        foreach (var r in rows)
        {
            // REMOVED puts the old value back; ADDED / CHANGED write the new one.
            string value = r.Change == "CHANGED" ? r.Detail.Split("  →  ").Last() : r.Detail;
            string kind = KindOf(value);
            string? key = Quote(r.Key.Length == 0 ? root : root + "\\" + r.Key);
            string? name = r.Name.Length == 0 ? null : Quote(r.Name);
            string? data = Quote(value[(value.IndexOf(':') + 1)..]);
            string line = $"reg add {key} /v {name} /t {kind} /d {data} /f";
            if (kind.Length == 0 || key is null || name is null || data is null || sb.Length + line.Length > maxLength)
            {
                skipped++;
                continue;
            }
            if (sb.Length > 0) sb.Append(" & ");
            sb.Append(line);
        }
        return (sb.ToString(), skipped);
    }

    /// <summary>
    /// Quotes an argument for cmd.exe and reg.exe, so characters like &amp; stay data. Null when quotes
    /// can't protect it: a quote or trailing backslash ends them early, and cmd expands % inside them.
    /// </summary>
    internal static string? Quote(string arg) =>
        arg.EndsWith('\\') || arg.Any(c => c is '"' or '%' || char.IsControl(c)) ? null : $"\"{arg}\"";

    // ── helpers ──────────────────────────────────────────────────────────────

    private static DiffRow Row(string change, string hex, string mapKey, string detail)
    {
        int sep = mapKey.LastIndexOf("||", StringComparison.Ordinal);
        return new DiffRow
        {
            Change = change,
            Hex = hex,
            Key = sep <= 0 ? "" : mapKey[..sep],
            Name = sep < 0 ? mapKey : mapKey[(sep + 2)..],
            Detail = detail,
        };
    }

    private static (RegistryHive hive, string subPath) ParseRoot(string root)
    {
        string r = root.Trim().TrimEnd('\\');
        int slash = r.IndexOf('\\');
        string hivePart = (slash < 0 ? r : r[..slash]).ToUpperInvariant();
        string rest = slash < 0 ? "" : r[(slash + 1)..];
        RegistryHive hive = hivePart switch
        {
            "HKLM" or "HKEY_LOCAL_MACHINE" => RegistryHive.LocalMachine,
            "HKCU" or "HKEY_CURRENT_USER" => RegistryHive.CurrentUser,
            "HKCR" or "HKEY_CLASSES_ROOT" => RegistryHive.ClassesRoot,
            "HKU" or "HKEY_USERS" => RegistryHive.Users,
            _ => throw new InvalidOperationException("Scope must start with HKLM\\, HKCU\\, HKCR\\ or HKU\\"),
        };
        return (hive, rest);
    }

    private static string FormatValue(RegistryKey key, string name)
    {
        try
        {
            var kind = key.GetValueKind(name);
            object? v = key.GetValue(name, null, RegistryValueOptions.DoNotExpandEnvironmentNames);
            return kind switch
            {
                RegistryValueKind.DWord => "DWORD:" + Convert.ToUInt32(Convert.ToInt64(v) & 0xFFFFFFFF),
                RegistryValueKind.QWord => "QWORD:" + v,
                RegistryValueKind.String => "SZ:" + v,
                RegistryValueKind.ExpandString => "EXPAND:" + v,
                RegistryValueKind.MultiString => "MULTI:" + string.Join("|", (string[])(v ?? Array.Empty<string>())),
                RegistryValueKind.Binary => "BIN:" + BitConverter.ToString(((byte[])(v ?? Array.Empty<byte>())).Take(24).ToArray()),
                _ => "OTHER:" + v,
            };
        }
        catch { return "UNREADABLE"; }
    }

    private static string KindOf(string formatted) => formatted.Split(':')[0] switch
    {
        "DWORD" => "REG_DWORD",
        "QWORD" => "REG_QWORD",
        "SZ" => "REG_SZ",
        "EXPAND" => "REG_EXPAND_SZ",
        _ => "",
    };
}
