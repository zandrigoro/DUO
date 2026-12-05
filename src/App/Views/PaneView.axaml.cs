using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Duo.App.ViewModels;

namespace Duo.App.Views;

public partial class PaneView : UserControl
{
    public PaneView()
    {
        InitializeComponent();

        // A click anywhere in the pane makes it the active pane.
        AddHandler(PointerPressedEvent, OnPointerPressed, RoutingStrategies.Tunnel);
    }

    private void OnPointerPressed(object? sender, PointerPressedEventArgs e) =>
        (DataContext as PaneViewModel)?.ActivateCommand.Execute(null);
}
