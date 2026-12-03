unit ZPAudVizEffects;

interface

uses Windows, ActiveX;

{$A8}

const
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

type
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
    Seed, ExpectedRevision: Int64;
  end;
  TZPEffectParameterValue = record
    ID, Reserved: Cardinal;
    Value: Single;
    Reserved2: Cardinal;
  end;
  PZPEffectParameterValue = ^TZPEffectParameterValue;
  TZPEffectParameterBatch = record
    Size, Version, EffectID, Count: Cardinal;
    ExpectedRevision: Int64;
    Reserved: array[0..1] of Cardinal;
  end;
  TZPEffectStatus = record
    Size, Version, RequestedID, ActiveID, PendingID, RequestedQuality, EffectiveQuality: Cardinal;
    TransitionMode, Flags: Cardinal;
    LastResult: HResult;
    TransitionProgress: Single;
    Reserved0: Cardinal;
    RequestedSerial, CompletedSerial, Revision, Seed, AppliedTime: Int64;
    Reserved: array[0..1] of Cardinal;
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
    function SelectEffect(const Request: TZPEffectSelection; var Serial: Int64): HResult; stdcall;
    function SetParameters(const Batch: TZPEffectParameterBatch; Values: PZPEffectParameterValue;
      var Serial: Int64): HResult; stdcall;
    function GetParameters(EffectID: Cardinal; var Revision: Int64; Values: PZPEffectParameterValue;
      Capacity: Cardinal; var Required: Cardinal): HResult; stdcall;
    function ResetDefaults(EffectID: Cardinal; ExpectedRevision: Int64; var Serial: Int64): HResult; stdcall;
    function GetEffectStatus(var Status: TZPEffectStatus): HResult; stdcall;
  end;

implementation

end.
