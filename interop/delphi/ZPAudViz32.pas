unit ZPAudViz32;

{ Standalone interface for Delphi 7 / Windows Win32.
  Matches include/ZPAudViz.h and include/ZPAudVizEffects.h.
  Core ABI v1 is frozen; the Milestone 2 effects interface is provisional.
  Only standard RTL/Windows COM units are required. Do not combine this unit
  with the legacy split bindings in the same uses clause. }

{$IFDEF WIN64}
  {$MESSAGE FATAL 'Use ZPAudViz64 in a Win64 target.'}
{$ENDIF}

interface

uses Windows, ActiveX;

{$A8}
{$J-}

type
  { Delphi 7 has no UInt64. Int64 preserves the unsigned 64-bit wire bits;
    treat seeds/revisions as bit patterns and use the named ANY_REVISION constant. }
  TZPAudVizUInt64 = Int64;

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

  IID_IZPAudVizSettings: TGUID = '{51B83D31-AB06-47FD-ABD7-99739F927539}';
  ZP_SETTINGS_VERSION = 1;
  ZP_SETTINGS_MAX_VALUES = 8;
  ZP_SETTINGS_STARTUP = 1;
  ZP_SETTINGS_LIMIT = 2;
  ZP_SETTINGS_RATE = 4;
  ZP_SETTINGS_QUALITY = 8;
  ZP_SETTINGS_PARAMETER = 16;
  ZP_SETTINGS_LIBRARY = 32;
  ZP_SETTINGS_RECONNECT = 64;
  ZP_SETTINGS_QUALITY_EDITABLE = 1;
  ZP_E_SETTINGS_STORAGE = HResult($80040228);

  ZP_EFFECTS_VERSION = 1;
  ZP_EFFECT_RIBBON = 1;
  ZP_EFFECT_LOW = 0;
  ZP_EFFECT_BALANCED = 1;
  ZP_EFFECT_HIGH = 2;
  ZP_EFFECT_SEED_CONFIGURATION = 0;
  ZP_EFFECT_SEED_KEEP = 1;
  ZP_EFFECT_SEED_EXPLICIT = 2;
  ZP_EFFECT_PENDING = 1;
  ZP_EFFECT_CPU_FALLBACK = 2;
  ZP_EFFECT_INACTIVE = 4;
  ZP_E_EFFECT_NOT_AVAILABLE = HResult($80040221);
  ZP_E_EFFECT_STALE = HResult($8007051A);
  IID_IZPAudVizEffects: TGUID = '{7A27654D-1614-454B-8083-1FD263264834}';

  ZP_EFFECT_FLOAT = 0;
  ZP_EFFECT_INTEGER = 1;
  ZP_EFFECT_STRUCTURAL = 1;
  ZP_EFFECT_READY = 1;
  ZP_EFFECT_STATEFUL = 2;
  ZP_EFFECT_TRANSITION_NONE = 0;
  ZP_EFFECT_TRANSITION_FROZEN_FADE = 1;
  { ANY_REVISION is for SelectEffect only. Set/reset require an exact revision. }
  ZP_EFFECT_ANY_REVISION: TZPAudVizUInt64 = -1;
  ZPAUDVIZ_DLL_NAME = 'ZPAudViz.dll';
  ZPAUDVIZ_GET_CLASS_OBJECT = 'DllGetClassObject';
  ZPAUDVIZ_CAN_UNLOAD_NOW = 'DllCanUnloadNow';
  ZP_PIN_ID_INPUT = 'input';
  ZP_PIN_ID_AUDIO = 'audio';
  ZP_PIN_ID_VIDEO = 'video';

type
  TZPAudVizCapabilities = record
    Size, Version, Flags, MaxWidth, MaxHeight: Cardinal;
    DefaultResolutionLimit, MaximumResolutionLimit, Reserved: Cardinal;
  end;

  TZPAudVizConfiguration = record
    Size, Version, Width, Height, ViewportWidth, ViewportHeight: Cardinal;
    FpsNumerator, FpsDenominator, RenderPolicy, ResolutionLimit: Cardinal;
    Seed: TZPAudVizUInt64;
    Reserved: array[0..7] of Cardinal;
  end;

  TZPAudVizStatus = record
    Size, Version, State, RenderMode: Cardinal;
    LastVideoResult: HResult;
    Flags, Width, Height, FpsNumerator, FpsDenominator: Cardinal;
    Generated, Delivered, Dropped, AudioSamples, AudioBytes, ReadbackBusy: TZPAudVizUInt64;
    ReadbackNanoseconds, CopyNanoseconds, MaxQueueDepth: TZPAudVizUInt64;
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

  TZPEffectCatalogInfo = record
    Size, Version, Count, Revision: Cardinal;
    Reserved: array[0..3] of Cardinal;
  end;
  TZPEffectInfo = record
    Size, Version, ID, Family, Flags, DefaultQuality, ParameterCount, PaletteCount: Cardinal;
    Revision: Cardinal;
    Reserved: array[0..2] of Cardinal;
  end;
  TZPEffectParameterInfo = record
    Size, Version, ID, ValueType, Flags, ValueUnit: Cardinal;
    Minimum, Maximum, Step, DefaultValue: Single;
    EnumCount, Reserved: Cardinal;
  end;
  TZPEffectPaletteInfo = record
    Size, Version, ID, ParameterID: Cardinal;
    Reserved: array[0..3] of Cardinal;
  end;
  TZPEffectSelection = record
    Size, Version, EffectID, Quality, TransitionMilliseconds, SeedPolicy: Cardinal;
    Reserved: array[0..1] of Cardinal;
    Seed, ExpectedRevision: TZPAudVizUInt64;
  end;
  TZPEffectParameterValue = record
    ID, Reserved: Cardinal;
    Value: Single;
    Reserved2: Cardinal;
  end;
  PZPEffectParameterValue = ^TZPEffectParameterValue;
  TZPEffectParameterBatch = record
    Size, Version, EffectID, Count: Cardinal;
    ExpectedRevision: TZPAudVizUInt64;
    Reserved: array[0..1] of Cardinal;
  end;
  TZPEffectStatus = record
    Size, Version, RequestedID, ActiveID, PendingID, RequestedQuality, EffectiveQuality: Cardinal;
    TransitionMode, Flags: Cardinal;
    LastResult: HResult;
    TransitionProgress: Single;
    Reserved0: Cardinal;
    RequestedSerial, CompletedSerial, Revision, Seed: TZPAudVizUInt64;
    AppliedTime: Int64;
    Reserved: array[0..1] of Cardinal;
  end;
  TZPSettingsSnapshot = record
    Size, Version: Cardinal;
    Revision: TZPAudVizUInt64;
    StartupID, ResolutionLimit, FpsNumerator, FpsDenominator: Cardinal;
    EffectID, Quality, Flags, Count: Cardinal;
    Values: array[0..ZP_SETTINGS_MAX_VALUES-1] of TZPEffectParameterValue;
  end;
  TZPSettingsEdit = record
    Field, EffectID, ParameterID, First, Second: Cardinal;
    Value: Single;
  end;
  PZPSettingsEdit = ^TZPSettingsEdit;
  TZPSettingsResult = record
    Size, Version: Cardinal;
    Revision: TZPAudVizUInt64;
    Flags, EffectID: Cardinal;
  end;
  IZPAudVizSettings = interface(IUnknown)
    ['{51B83D31-AB06-47FD-ABD7-99739F927539}']
    function ReadSettings(EffectID: Cardinal; var Snapshot: TZPSettingsSnapshot): HResult; stdcall;
    function CommitSettings(ExpectedRevision: TZPAudVizUInt64; Count: Cardinal;
      Edits: PZPSettingsEdit; var Change: TZPSettingsResult): HResult; stdcall;
    function RefreshSettings(var Change: TZPSettingsResult): HResult; stdcall;
    function ManageEffects(Owner: HWND; StagedID: Cardinal; var Change: TZPSettingsResult): HResult; stdcall;
  end;

  IZPAudVizEffects = interface(IUnknown)
    ['{7A27654D-1614-454B-8083-1FD263264834}']
    function GetCatalog(var Info: TZPEffectCatalogInfo): HResult; stdcall;
    function GetEffect(Index: Cardinal; var Info: TZPEffectInfo; Name: PWideChar;
      Capacity: Cardinal; var Required: Cardinal): HResult; stdcall;
    function GetParameter(EffectID, Index: Cardinal; var Info: TZPEffectParameterInfo;
      Name: PWideChar; Capacity: Cardinal; var Required: Cardinal): HResult; stdcall;
    function GetPalette(EffectID, Index: Cardinal; var Info: TZPEffectPaletteInfo;
      Name: PWideChar; Capacity: Cardinal; var Required: Cardinal): HResult; stdcall;
    function SelectEffect(const Request: TZPEffectSelection; var Serial: TZPAudVizUInt64): HResult; stdcall;
    function SetParameters(const Batch: TZPEffectParameterBatch; Values: PZPEffectParameterValue;
      var Serial: TZPAudVizUInt64): HResult; stdcall;
    function GetParameters(EffectID: Cardinal; var Revision: TZPAudVizUInt64; Values: PZPEffectParameterValue;
      Capacity: Cardinal; var Required: Cardinal): HResult; stdcall;
    function ResetDefaults(EffectID: Cardinal; ExpectedRevision: TZPAudVizUInt64; var Serial: TZPAudVizUInt64): HResult; stdcall;
    function GetEffectStatus(var Status: TZPEffectStatus): HResult; stdcall;
  end;


  { Resolve these undecorated exports with GetProcAddress after loading the
    matching DLL by absolute path. Keep the module loaded until every COM
    reference is released and DllCanUnloadNow returns S_OK. }
  TZPAudVizDllGetClassObject = function(const ClassID, InterfaceID: TGUID;
    var Obj): HResult; stdcall;
  TZPAudVizDllCanUnloadNow = function: HResult; stdcall;

{ All record parameters are fixed-size and caller-owned; reserved words must
  be zero. Names use PWideChar/UTF-16 in BOTH targets. Capacities/required
  lengths include the NUL terminator. HRESULTs are returned without safecall.
  Initializers below clear the record and set Size/Version. Fill the effect ID,
  count and exact revision after initializing a parameter batch. }
procedure ZPAudVizDefaultConfiguration(var Value: TZPAudVizConfiguration);
procedure ZPAudVizInitCapabilities(var Value: TZPAudVizCapabilities);
procedure ZPAudVizInitStatus(var Value: TZPAudVizStatus);
procedure ZPAudVizInitEffectCatalogInfo(var Value: TZPEffectCatalogInfo);
procedure ZPAudVizInitEffectInfo(var Value: TZPEffectInfo);
procedure ZPAudVizInitEffectParameterInfo(var Value: TZPEffectParameterInfo);
procedure ZPAudVizInitEffectPaletteInfo(var Value: TZPEffectPaletteInfo);
procedure ZPAudVizInitEffectSelection(var Value: TZPEffectSelection);
procedure ZPAudVizInitEffectParameterBatch(var Value: TZPEffectParameterBatch);
procedure ZPAudVizInitEffectStatus(var Value: TZPEffectStatus);

procedure ZPAudVizInitSettingsSnapshot(var Value: TZPSettingsSnapshot);
procedure ZPAudVizInitSettingsEdit(var Value: TZPSettingsEdit);
procedure ZPAudVizInitSettingsResult(var Value: TZPSettingsResult);

implementation

procedure ZPAudVizDefaultConfiguration(var Value: TZPAudVizConfiguration);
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

procedure ZPAudVizInitCapabilities(var Value: TZPAudVizCapabilities);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_ABI_VERSION;
end;

procedure ZPAudVizInitStatus(var Value: TZPAudVizStatus);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_ABI_VERSION;
end;

procedure ZPAudVizInitEffectCatalogInfo(var Value: TZPEffectCatalogInfo);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
end;

procedure ZPAudVizInitEffectInfo(var Value: TZPEffectInfo);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
end;

procedure ZPAudVizInitEffectParameterInfo(var Value: TZPEffectParameterInfo);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
end;

procedure ZPAudVizInitEffectPaletteInfo(var Value: TZPEffectPaletteInfo);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
end;

procedure ZPAudVizInitEffectSelection(var Value: TZPEffectSelection);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
  Value.EffectID := ZP_EFFECT_RIBBON;
  Value.Quality := ZP_EFFECT_BALANCED;
  Value.TransitionMilliseconds := 1500;
  Value.SeedPolicy := ZP_EFFECT_SEED_CONFIGURATION;
  Value.ExpectedRevision := ZP_EFFECT_ANY_REVISION;
end;

procedure ZPAudVizInitEffectParameterBatch(var Value: TZPEffectParameterBatch);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
end;

procedure ZPAudVizInitEffectStatus(var Value: TZPEffectStatus);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_EFFECTS_VERSION;
end;

procedure ZPAudVizInitSettingsSnapshot(var Value: TZPSettingsSnapshot);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_SETTINGS_VERSION;
end;

procedure ZPAudVizInitSettingsEdit(var Value: TZPSettingsEdit);
begin
  FillChar(Value, SizeOf(Value), 0);
end;

procedure ZPAudVizInitSettingsResult(var Value: TZPSettingsResult);
begin
  FillChar(Value, SizeOf(Value), 0);
  Value.Size := SizeOf(Value);
  Value.Version := ZP_SETTINGS_VERSION;
end;

end.
