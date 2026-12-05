namespace Duo.Core.Platform;

/// <summary>Thrown by Platform stubs: the feature exists as an interface but is not implemented for this OS yet.</summary>
public sealed class PlatformFeatureNotImplementedException : NotSupportedException
{
    public PlatformFeatureNotImplementedException(string feature, PlatformOs os)
        : base($"{feature} is not implemented yet on {os}.")
    {
        Feature = feature;
        Os = os;
    }

    public string Feature { get; }

    public PlatformOs Os { get; }
}
