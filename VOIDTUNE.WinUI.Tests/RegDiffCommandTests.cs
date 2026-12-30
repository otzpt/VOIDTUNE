using VOIDTUNE.WinUI.Services;

namespace VOIDTUNE.WinUI.Tests;

public class RegDiffCommandTests
{
    private static (string Commands, int Skipped) Copy(params (string Name, string Value)[] added) =>
        RegDiffService.ToCommands(
            RegDiffService.Diff(new(), added.ToDictionary(v => "Key||" + v.Name, v => v.Value)), @"HKCU\Test");

    [Fact]
    public void Values_are_quoted_and_joined_on_one_line() =>
        Assert.Equal(
            (@"reg add ""HKCU\Test\Key"" /v ""a"" /t REG_SZ /d ""x&calc"" /f & reg add ""HKCU\Test\Key"" /v ""b"" /t REG_DWORD /d ""1"" /f", 0),
            Copy(("a", "SZ:x&calc"), ("b", "DWORD:1")));

    [Theory]
    [InlineData("a", "SZ:x\" & calc & \"")]
    [InlineData("a\" & calc & \"", "SZ:x")]
    [InlineData("a", "EXPAND:%SystemRoot%\\x")]
    [InlineData("a", "SZ:C:\\folder\\")]
    [InlineData("a", "SZ:one\r\ntwo")]
    [InlineData("a", "BIN:00-01")]
    [InlineData("", "SZ:default value")]
    public void Unsafe_or_unsupported_values_are_left_out(string name, string value) =>
        Assert.Equal(("", 1), Copy((name, value)));

    [Fact]
    public void Removed_values_are_put_back()
    {
        var rows = RegDiffService.Diff(new() { ["||a"] = "SZ:old" }, new());
        Assert.Equal((@"reg add ""HKCU\Test"" /v ""a"" /t REG_SZ /d ""old"" /f", 0), RegDiffService.ToCommands(rows, @"HKCU\Test"));
    }

    [Fact]
    public void Commands_stay_within_the_cmd_line_limit()
    {
        var (commands, skipped) = Copy(Enumerable.Range(0, 300).Select(i => ($"value{i}", "DWORD:1")).ToArray());
        Assert.InRange(commands.Length, 1, 8100);
        Assert.True(skipped > 0);
    }
}
