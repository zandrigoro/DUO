using Duo.Core;

namespace Duo.Tests;

public class AppInfoTests
{
    [Fact]
    public void Name_IsDuo()
    {
        Assert.Equal("DUO", AppInfo.Name);
    }
}
