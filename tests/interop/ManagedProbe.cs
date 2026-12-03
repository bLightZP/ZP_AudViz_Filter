using System;
using System.Runtime.InteropServices;
using System.Text;
using ZPAudViz.Interop;

internal static class ManagedProbe
{
    private const int BufferTooSmall = unchecked((int)0x8007007a);

    private static void Expect(bool value, string test)
    {
        if (!value) throw new InvalidOperationException(test);
    }

    private static void Size<T>(int expected)
    {
        Expect(Marshal.SizeOf(typeof(T)) == expected, typeof(T).Name);
    }

    [STAThread]
    public static void Main()
    {
        Size<Capabilities>(32); Size<Configuration>(80); Size<Status>(128);
        Size<EffectCatalogInfo>(32); Size<EffectInfo>(48); Size<EffectParameterInfo>(48);
        Size<EffectPaletteInfo>(32); Size<EffectSelection>(48); Size<EffectParameterValue>(16);
        Size<EffectParameterBatch>(32); Size<EffectStatus>(96);
        Expect(Marshal.OffsetOf(typeof(EffectStatus), "AppliedTime").ToInt32() == 80, "media time offset");

        object filter = AudViz.CreateFilter();
        try
        {
            var control = (IZPAudVizControl)filter;
            var effects = (IZPAudVizEffects)filter;
            var caps = Capabilities.Create();
            var config = Configuration.Create();
            var core = Status.Create();
            config.Seed = 0xf0123456789abcdeUL;
            Marshal.ThrowExceptionForHR(control.GetCapabilities(ref caps));
            Marshal.ThrowExceptionForHR(control.SetConfiguration(ref config));
            Marshal.ThrowExceptionForHR(control.GetStatus(ref core));

            var catalog = EffectCatalogInfo.Create();
            Marshal.ThrowExceptionForHR(effects.GetCatalog(ref catalog));
            Expect(catalog.Count > 0, "catalog");
            var info = EffectInfo.Create();
            uint needed;
            Expect(effects.GetEffect(0, ref info, null, 0, out needed) == BufferTooSmall, "size effect name");
            var name = new StringBuilder(checked((int)needed));
            Marshal.ThrowExceptionForHR(effects.GetEffect(0, ref info, name, needed, out needed));
            Expect(info.Id == AudViz.ZP_EFFECT_RIBBON && name.Length + 1 == needed, "effect name");

            Marshal.ThrowExceptionForHR(((IZPAudVizViewport)filter).SetViewportSize(321, 179));
            var param = EffectParameterInfo.Create();
            Expect(effects.GetParameter(info.Id, 0, ref param, null, 0, out needed) == BufferTooSmall, "size parameter name");
            name = new StringBuilder(checked((int)needed));
            Marshal.ThrowExceptionForHR(effects.GetParameter(info.Id, 0, ref param, name, needed, out needed));
            Expect(name.Length > 0, "parameter name");

            var palette = EffectPaletteInfo.Create();
            Expect(effects.GetPalette(info.Id, 0, ref palette, null, 0, out needed) == BufferTooSmall, "size palette name");
            name = new StringBuilder(checked((int)needed));
            Marshal.ThrowExceptionForHR(effects.GetPalette(info.Id, 0, ref palette, name, needed, out needed));
            Expect(name.Length > 0, "palette name");

            var status = EffectStatus.Create();
            Marshal.ThrowExceptionForHR(effects.GetEffectStatus(ref status));
            Expect(status.Seed == config.Seed, "64-bit seed");
            ulong revision, serial;
            Expect(effects.GetParameters(status.RequestedId, out revision, null, 0, out needed) == BufferTooSmall,
                   "size parameter array");
            var values = new EffectParameterValue[needed];
            Marshal.ThrowExceptionForHR(effects.GetParameters(status.RequestedId, out revision, values, needed, out needed));
            var batch = EffectParameterBatch.Create(status.RequestedId, needed, revision);
            Expect(effects.SetParameters(ref batch, values, out serial) == AudViz.ZP_S_OPERATION_PENDING &&
                   serial > revision, "parameter array round trip");
            Expect(effects.ResetDefaults(status.RequestedId, revision, out serial) == AudViz.ZP_E_EFFECT_STALE,
                   "stale revision");
            var unavailable = EffectSelection.Create(0);
            Expect(effects.SelectEffect(ref unavailable, out serial) == AudViz.ZP_E_EFFECT_NOT_AVAILABLE,
                   "unavailable effect");
        }
        finally
        {
            Marshal.ReleaseComObject(filter);
        }
    }
}
