using System;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Xaml.Controls;

namespace VOIDTUNE.WinUI.Views;

/// <summary>
/// WinUI allows one open ContentDialog per window and throws when a second one is shown, which
/// ends the click handler halfway. Every dialog goes through here and waits for the previous one
/// to finish closing.
/// </summary>
internal static class DialogQueue
{
    private static readonly SemaphoreSlim Turn = new(1, 1);

    public static async Task<ContentDialogResult> ShowQueuedAsync(this ContentDialog dialog)
    {
        await Turn.WaitAsync();
        try { return await dialog.ShowAsync(); }
        finally { Turn.Release(); }
    }
}
