using Avalonia.Controls;
using Duo.App.ViewModels;

namespace Duo.App;

public partial class MainWindow : Window
{
    public MainWindow()
    {
        InitializeComponent();

        // The window reports its content height; Core decides the shown pane mode.
        SizeChanged += (_, e) => (DataContext as MainWindowViewModel)?.ReportWindowHeight(e.NewSize.Height);
    }
}
