using System.Globalization;
using Duo.App.Resources;
using Duo.Core.Layout;
using Duo.Core.Model;

namespace Duo.App.ViewModels;

/// <summary>
/// Shows the pane at one position. Holds no state of its own: everything is read from
/// <see cref="WindowLayoutState"/>, so after a swap the same position shows the other content.
/// </summary>
public sealed class PaneViewModel : ViewModelBase
{
    private readonly WindowLayoutState _state;

    public PaneViewModel(WindowLayoutState state, PaneSide side)
    {
        _state = state;
        Side = side;
        ActivateCommand = new RelayCommand(() => _state.SetActivePane(Side));
    }

    public PaneSide Side { get; }

    public RelayCommand ActivateCommand { get; }

    public bool IsActive => _state.ActivePane == Side;

    /// <summary>In "one pane" mode only the active pane is shown.</summary>
    public bool IsVisible => _state.EffectiveMode != PaneLayoutMode.One || IsActive;

    public string Title => IsActive
        ? Format(Strings.PaneTitleActiveFormat, SideName, Strings.PaneActiveMark)
        : SideName;

    public string PlacesText => Part(Strings.PanePartPlaces);

    public string TabsText => Format(Strings.PaneContentFormat, Part(Strings.PanePartTabs), ShownFolder);

    public string NavigationText => Format(Strings.PaneContentFormat, Part(Strings.PanePartNavigation), ShownFolder);

    public string TreeText => Part(Strings.PanePartTree);

    public string ListText => Part(Strings.PanePartList);

    public string StatusText => Part(Strings.PanePartStatus);

    private string SideName => Side == PaneSide.Left ? Strings.PaneLeft : Strings.PaneRight;

    /// <summary>The folder of the active tab of the content shown at this position.</summary>
    private string ShownFolder
    {
        get
        {
            PaneState pane = _state.PaneAt(Side);
            if (pane.TabSets.Count == 0)
            {
                return string.Empty;
            }

            TabSet set = pane.TabSets[Math.Clamp(pane.ActiveTabSetIndex, 0, pane.TabSets.Count - 1)];
            if (set.Tabs.Count == 0)
            {
                return string.Empty;
            }

            Tab tab = set.Tabs[Math.Clamp(set.ActiveTabIndex, 0, set.Tabs.Count - 1)];
            return tab.Target is FolderTarget folder ? folder.Path : string.Empty;
        }
    }

    /// <summary>Called by the window view model after the layout state changed.</summary>
    internal void Refresh() => Raise(
        nameof(IsActive), nameof(IsVisible), nameof(Title), nameof(PlacesText), nameof(TabsText),
        nameof(NavigationText), nameof(TreeText), nameof(ListText), nameof(StatusText));

    private string Part(string part) => Format(Strings.PanePlaceholderFormat, SideName, part);

    private static string Format(string format, params object[] args) =>
        string.Format(CultureInfo.CurrentCulture, format, args);
}
