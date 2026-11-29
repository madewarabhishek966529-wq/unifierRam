using System;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using UnifierRam.Desktop.ViewModels;

namespace UnifierRam.Desktop;

public sealed partial class MainWindow : Window
{
    public DashboardViewModel ViewModel { get; } = new();

    private readonly DispatcherQueueTimer _pollTimer;
    private readonly CancellationTokenSource _cts = new();

    public MainWindow()
    {
        InitializeComponent();
        SystemBackdrop = new MicaBackdrop();

        _pollTimer = DispatcherQueue.CreateTimer();
        _pollTimer.Interval = TimeSpan.FromSeconds(1);
        _pollTimer.Tick += async (_, _) => await SafeRefreshAsync();
        _pollTimer.Start();

        Closed += (_, _) =>
        {
            _pollTimer.Stop();
            _cts.Cancel();
            _cts.Dispose();
            ViewModel.Dispose();
        };

        _ = SafeRefreshAsync();
    }

    private async Task SafeRefreshAsync()
    {
        try
        {
            await ViewModel.RefreshAsync(_cts.Token);
        }
        catch (OperationCanceledException)
        {
        }
    }

    private async void OnRefreshClicked(object sender, RoutedEventArgs e)
    {
        await SafeRefreshAsync();
    }

    private async void OnProfileSelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (ProfileSelector.SelectedItem is ComboBoxItem item && item.Content is string name)
        {
            try
            {
                await ViewModel.SetProfileAsync(name, _cts.Token);
            }
            catch (OperationCanceledException)
            {
            }
        }
    }
}
