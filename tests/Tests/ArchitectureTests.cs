using System.Reflection;
using Duo.Core;

namespace Duo.Tests;

public class ArchitectureTests
{
    [Fact]
    public void Core_ReferencesOnlyTheBaseLibrary()
    {
        AssemblyName[] references = typeof(AppInfo).Assembly.GetReferencedAssemblies();

        Assert.DoesNotContain(references, r => r.Name!.StartsWith("Avalonia", StringComparison.OrdinalIgnoreCase));
        Assert.All(references, r => Assert.True(
            r.Name!.StartsWith("System", StringComparison.Ordinal) || r.Name == "netstandard",
            $"Core references {r.Name}; Core may only use the .NET base library."));
    }
}
