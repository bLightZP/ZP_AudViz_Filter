unit ZPAudVizControl;

interface

uses Windows, ActiveX;

{$A8}

const
  ZP_ABI_VERSION = 1;
  ZP_RESOLUTION_1440P = 1440;
  ZP_RESOLUTION_4K = 2160;
  ZP_STATUS_LOCAL_CLOCK = 1;
  ZP_STATUS_PROTOTYPE = 2;
  ZP_STATUS_RESOLUTION_CAPPED = 4;
  ZP_STATUS_RECONNECT_REQUIRED = 8;
  ZP_STATUS_VIDEO_SUSPENDED = 16;
  ZP_STATUS_DEGRADED = 32;
  ZP_STATUS_AUDIO_FAULT = 64;
  ZP_STATUS_ESTIMATED_TIMING = 128;
  ZP_CAP_RESOLUTION_LIMIT = 1;
  ZP_CAP_AUDIO_ANALYSIS = 2;
  ZP_CAP_CPU_FALLBACK = 4;
  ZP_ANALYSIS_INACTIVE = 0;
  ZP_ANALYSIS_REAL = 1;
  ZP_ANALYSIS_UNSUPPORTED = 2;
  ZP_ANALYSIS_UNTIMED = 3;
  ZP_ANALYSIS_STARVED = 4;
  ZP_ANALYSIS_OVERLOADED = 5;
  ZP_S_RECONNECT_REQUIRED = HResult($00040201);
  ZP_S_OPERATION_PENDING = HResult($00040202);
  CLSID_ZPAudViz: TGUID = '{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}';
  CLSID_ZPAudVizPropertyPage: TGUID = '{78309286-3529-4658-8127-773263B316C1}';
  IID_IZPAudVizViewport: TGUID = '{52898EC9-78D7-4B5B-A444-D2FB17156F9F}';
  IID_IZPAudVizControl: TGUID = '{F83B27F3-3F35-4D60-860D-E5E5B2512E73}';

 type
  TZPAudVizCapabilities = record
    Size, Version, Flags, MaxWidth, MaxHeight: Cardinal;
    DefaultResolutionLimit, MaximumResolutionLimit, Reserved: Cardinal;
  end;

  TZPAudVizConfiguration = record
    Size, Version, Width, Height, ViewportWidth, ViewportHeight: Cardinal;
    FpsNumerator, FpsDenominator, RenderPolicy, ResolutionLimit: Cardinal;
    Seed: Int64;
    Reserved: array[0..7] of Cardinal;
  end;

  TZPAudVizStatus = record
    Size, Version, State, RenderMode: Cardinal;
    LastVideoResult: HResult;
    Flags, Width, Height, FpsNumerator, FpsDenominator: Cardinal;
    Generated, Delivered, Dropped, AudioSamples, AudioBytes, ReadbackBusy: Int64;
    ReadbackNanoseconds, CopyNanoseconds, MaxQueueDepth: Int64;
    ResolutionLimit: Cardinal;
    LastAudioResult: HResult;
    AnalysisMode, AnalysisDrops: Cardinal;
  end;

  IZPAudVizViewport = interface(IUnknown)
    ['{52898EC9-78D7-4B5B-A444-D2FB17156F9F}']
    function SetViewportSize(Width, Height: LongWord): HResult; stdcall;
  end;

  IZPAudVizControl = interface(IUnknown)
    ['{F83B27F3-3F35-4D60-860D-E5E5B2512E73}']
    function GetCapabilities(var Value: TZPAudVizCapabilities): HResult; stdcall;
    function SetConfiguration(const Value: TZPAudVizConfiguration): HResult; stdcall;
    function GetStatus(var Value: TZPAudVizStatus): HResult; stdcall;
  end;

procedure DefaultConfiguration(var Value: TZPAudVizConfiguration);

implementation

procedure DefaultConfiguration(var Value: TZPAudVizConfiguration);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_ABI_VERSION;
  Value.Width := 1920;
  Value.Height := 1080;
  Value.ViewportWidth := 1280;
  Value.ViewportHeight := 720;
  Value.FpsNumerator := 60;
  Value.FpsDenominator := 1;
  Value.ResolutionLimit := ZP_RESOLUTION_1440P;
  Value.Seed := 1;
end;

end.
