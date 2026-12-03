// Windows COM interop for the ZP AudViz DirectShow filter. No unsafe code or external package required.
using System;
using System.Runtime.InteropServices;
using System.Text;

namespace ZPAudViz.Interop
{
    public static class AudViz
    {
        public static readonly Guid FilterClass = new Guid("E8DCDF26-7B71-4275-B4C7-22848D2BEB34");
        public static readonly Guid PropertyPageClass = new Guid("78309286-3529-4658-8127-773263B316C1");
        public const string InputPin = "input", AudioPin = "audio", VideoPin = "video";

        // The returned RCW also implements the host framework's standard IBaseFilter interface.
        public static object CreateFilter()
        {
            return Activator.CreateInstance(Type.GetTypeFromCLSID(FilterClass, true));
        }

        public const uint ZP_ABI_VERSION = 1;
        public const uint ZP_STATUS_LOCAL_CLOCK = 1;
        public const uint ZP_STATUS_PROTOTYPE = 2;
        public const uint ZP_STATUS_RESOLUTION_CAPPED = 4;
        public const uint ZP_STATUS_RECONNECT_REQUIRED = 8;
        public const uint ZP_STATUS_VIDEO_SUSPENDED = 16;
        public const uint ZP_STATUS_DEGRADED = 32;
        public const uint ZP_STATUS_AUDIO_FAULT = 64;
        public const uint ZP_STATUS_ESTIMATED_TIMING = 128;
        public const uint ZP_CAP_RESOLUTION_LIMIT = 1;
        public const uint ZP_CAP_AUDIO_ANALYSIS = 2;
        public const uint ZP_CAP_CPU_FALLBACK = 4;
        public const uint ZP_ANALYSIS_INACTIVE = 0;
        public const uint ZP_ANALYSIS_REAL = 1;
        public const uint ZP_ANALYSIS_UNSUPPORTED = 2;
        public const uint ZP_ANALYSIS_UNTIMED = 3;
        public const uint ZP_ANALYSIS_STARVED = 4;
        public const uint ZP_ANALYSIS_OVERLOADED = 5;
        public const uint ZP_RESOLUTION_1440P = 1440;
        public const uint ZP_RESOLUTION_4K = 2160;
        public const uint ZP_EFFECTS_VERSION = 1;
        public const uint ZP_EFFECT_RIBBON = 1;
        public const uint ZP_EFFECT_LOW = 0, ZP_EFFECT_BALANCED = 1, ZP_EFFECT_HIGH = 2;
        public const uint ZP_EFFECT_FLOAT = 0, ZP_EFFECT_INTEGER = 1;
        public const uint ZP_EFFECT_STRUCTURAL = 1;
        public const uint ZP_EFFECT_READY = 1, ZP_EFFECT_STATEFUL = 2;
        public const uint ZP_EFFECT_SEED_CONFIGURATION = 0, ZP_EFFECT_SEED_KEEP = 1, ZP_EFFECT_SEED_EXPLICIT = 2;
        public const uint ZP_EFFECT_TRANSITION_NONE = 0, ZP_EFFECT_TRANSITION_FROZEN_FADE = 1;
        public const uint ZP_EFFECT_PENDING = 1, ZP_EFFECT_CPU_FALLBACK = 2, ZP_EFFECT_INACTIVE = 4;
        public const ulong ZP_EFFECT_ANY_REVISION = ulong.MaxValue;
        public const int ZP_S_RECONNECT_REQUIRED = 0x00040201, ZP_S_OPERATION_PENDING = 0x00040202;
        public const int ZP_E_EFFECT_NOT_AVAILABLE = unchecked((int)0x80040221);
        public const int ZP_E_EFFECT_STALE = unchecked((int)0x8007051A);
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct Capabilities
    {
        public uint Size, Version, Flags, MaxWidth, MaxHeight;
        public uint DefaultResolutionLimit, MaximumResolutionLimit, Reserved;

        public static Capabilities Create()
        {
            return new Capabilities
            {
                Size = (uint)Marshal.SizeOf(typeof(Capabilities)),
                Version = AudViz.ZP_ABI_VERSION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct Configuration
    {
        public uint Size, Version, Width, Height, ViewportWidth, ViewportHeight;
        public uint FpsNumerator, FpsDenominator, RenderPolicy, ResolutionLimit;
        public ulong Seed;
        public uint Reserved0, Reserved1, Reserved2, Reserved3, Reserved4, Reserved5, Reserved6, Reserved7;

        public static Configuration Create()
        {
            return new Configuration
            {
                Size = (uint)Marshal.SizeOf(typeof(Configuration)),
                Version = AudViz.ZP_ABI_VERSION,
                Width = 1920, Height = 1080,
                ViewportWidth = 1280, ViewportHeight = 720,
                FpsNumerator = 60, FpsDenominator = 1,
                ResolutionLimit = AudViz.ZP_RESOLUTION_1440P, Seed = 1
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct Status
    {
        public uint Size, Version, State, RenderMode;
        public int LastVideoResult;
        public uint Flags, Width, Height, FpsNumerator, FpsDenominator;
        public ulong Generated, Delivered, Dropped, AudioSamples, AudioBytes, ReadbackBusy;
        public ulong ReadbackNanoseconds, CopyNanoseconds, MaxQueueDepth;
        public uint ResolutionLimit;
        public int LastAudioResult;
        public uint AnalysisMode, AnalysisDrops;

        public static Status Create()
        {
            return new Status
            {
                Size = (uint)Marshal.SizeOf(typeof(Status)),
                Version = AudViz.ZP_ABI_VERSION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectCatalogInfo
    {
        public uint Size, Version, Count, Revision, Reserved0, Reserved1, Reserved2, Reserved3;

        public static EffectCatalogInfo Create()
        {
            return new EffectCatalogInfo
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectCatalogInfo)),
                Version = AudViz.ZP_EFFECTS_VERSION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectInfo
    {
        public uint Size, Version, Id, Family, Flags, DefaultQuality, ParameterCount, PaletteCount;
        public uint Revision, Reserved0, Reserved1, Reserved2;

        public static EffectInfo Create()
        {
            return new EffectInfo
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectInfo)),
                Version = AudViz.ZP_EFFECTS_VERSION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectParameterInfo
    {
        public uint Size, Version, Id, Type, Flags, Unit;
        public float Minimum, Maximum, Step, DefaultValue;
        public uint EnumCount, Reserved;

        public static EffectParameterInfo Create()
        {
            return new EffectParameterInfo
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectParameterInfo)),
                Version = AudViz.ZP_EFFECTS_VERSION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectPaletteInfo
    {
        public uint Size, Version, Id, ParameterId, Reserved0, Reserved1, Reserved2, Reserved3;

        public static EffectPaletteInfo Create()
        {
            return new EffectPaletteInfo
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectPaletteInfo)),
                Version = AudViz.ZP_EFFECTS_VERSION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectSelection
    {
        public uint Size, Version, EffectId, Quality, TransitionMilliseconds, SeedPolicy, Reserved0, Reserved1;
        public ulong Seed, ExpectedRevision;

        public static EffectSelection Create(uint effectId)
        {
            return new EffectSelection
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectSelection)),
                Version = AudViz.ZP_EFFECTS_VERSION,
                EffectId = effectId, Quality = AudViz.ZP_EFFECT_BALANCED,
                ExpectedRevision = AudViz.ZP_EFFECT_ANY_REVISION
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectParameterValue
    {
        public uint Id, Reserved;
        public float Value;
        public uint Reserved2;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectParameterBatch
    {
        public uint Size, Version, EffectId, Count;
        public ulong ExpectedRevision;
        public uint Reserved0, Reserved1;

        public static EffectParameterBatch Create(uint effectId, uint count, ulong revision)
        {
            return new EffectParameterBatch
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectParameterBatch)),
                Version = AudViz.ZP_EFFECTS_VERSION,
                EffectId = effectId, Count = count, ExpectedRevision = revision
            };
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    public struct EffectStatus
    {
        public uint Size, Version, RequestedId, ActiveId, PendingId, RequestedQuality, EffectiveQuality;
        public uint TransitionMode, Flags;
        public int LastResult;
        public float TransitionProgress;
        public uint Reserved0;
        public ulong RequestedSerial, CompletedSerial, Revision, Seed;
        public long AppliedTime;
        public uint TailReserved0, TailReserved1;

        public static EffectStatus Create()
        {
            return new EffectStatus
            {
                Size = (uint)Marshal.SizeOf(typeof(EffectStatus)),
                Version = AudViz.ZP_EFFECTS_VERSION
            };
        }
    }

    [ComImport, Guid("52898EC9-78D7-4B5B-A444-D2FB17156F9F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IZPAudVizViewport
    {
        [PreserveSig] int SetViewportSize(uint width, uint height);
    }

    // PreserveSig exposes pending/reconnect success codes and the buffer-sizing HRESULT.
    [ComImport, Guid("F83B27F3-3F35-4D60-860D-E5E5B2512E73"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IZPAudVizControl
    {
        [PreserveSig] int GetCapabilities([In, Out] ref Capabilities value);
        [PreserveSig] int SetConfiguration([In] ref Configuration value);
        [PreserveSig] int GetStatus([In, Out] ref Status value);
    }

    [ComImport, Guid("7A27654D-1614-454B-8083-1FD263264834"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IZPAudVizEffects
    {
        [PreserveSig] int GetCatalog([In, Out] ref EffectCatalogInfo info);
        [PreserveSig] int GetEffect(uint index, [In, Out] ref EffectInfo info,
            [Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder name, uint capacity, out uint required);
        [PreserveSig] int GetParameter(uint effectId, uint index, [In, Out] ref EffectParameterInfo info,
            [Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder name, uint capacity, out uint required);
        [PreserveSig] int GetPalette(uint effectId, uint index, [In, Out] ref EffectPaletteInfo info,
            [Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder name, uint capacity, out uint required);
        [PreserveSig] int SelectEffect([In] ref EffectSelection request, out ulong serial);
        // batch.Count must equal the number of elements supplied in values.
        [PreserveSig] int SetParameters([In] ref EffectParameterBatch batch,
            [In, MarshalAs(UnmanagedType.LPArray)] EffectParameterValue[] values, out ulong serial);
        [PreserveSig] int GetParameters(uint effectId, out ulong revision,
            [Out, MarshalAs(UnmanagedType.LPArray, SizeParamIndex = 3)] EffectParameterValue[] values,
            uint capacity, out uint required);
        [PreserveSig] int ResetDefaults(uint effectId, ulong expectedRevision, out ulong serial);
        [PreserveSig] int GetEffectStatus([In, Out] ref EffectStatus status);
    }
}
