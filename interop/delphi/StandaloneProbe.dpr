program StandaloneProbe;

{$APPTYPE CONSOLE}

uses Windows, ActiveX, SysUtils, ComObj, ProbePreferences, ZPAudVizHost,
{$IFDEF WIN64}
  ZPAudViz64;
{$ELSE}
  ZPAudViz32;
{$ENDIF}

type
{$IFDEF WIN64}
  TAddress = UInt64;
{$ELSE}
  TAddress = Cardinal;
{$ENDIF}

procedure Check(Value: Boolean; const Text: string);
begin
  if not Value then raise Exception.Create(Text);
end;

procedure Run;
var
  Module: HMODULE;
  UnloadPoll: Integer;
  Path: WideString;
  GetClass: TZPAudVizDllGetClassObject;
  CanUnload: TZPAudVizDllCanUnloadNow;
  DisplayName: WideString;
  Factory: IClassFactory;
  Instance, ControlIdentity, EffectsIdentity: IUnknown;
  Settings: IZPAudVizSettings;
  Snapshot: TZPSettingsSnapshot;
  Edit: TZPSettingsEdit;
  Change: TZPSettingsResult;
  Control: IZPAudVizControl;
  Viewport: IZPAudVizViewport;
  Effects: IZPAudVizEffects;
  Caps: TZPAudVizCapabilities;
  Config: TZPAudVizConfiguration;
  CoreStatus: TZPAudVizStatus;
  Catalog: TZPEffectCatalogInfo;
  Info: TZPEffectInfo;
  Parameter: TZPEffectParameterInfo;
  Palette: TZPEffectPaletteInfo;
  Selection: TZPEffectSelection;
  Batch: TZPEffectParameterBatch;
  Status: TZPEffectStatus;
  Values: array[0..7] of TZPEffectParameterValue;
  Name: array[0..127] of WideChar;
  Required, Index, EffectID, ParameterCount: Cardinal;
  Serial, Revision, HighSeed: TZPAudVizUInt64;
begin
  Check(ParamCount = 1, 'StandaloneProbe <absolute DLL path>');
  Check(SizeOf(TZPAudVizUInt64) = 8, '64-bit wire scalar');
  Check((SizeOf(Caps) = 32) and (SizeOf(Config) = 80) and (SizeOf(CoreStatus) = 128), 'Core sizes');
  Check(TAddress(@Config.Seed)-TAddress(@Config) = 40, 'Config seed offset');
  Check(TAddress(@CoreStatus.Generated)-TAddress(@CoreStatus) = 40, 'Core counter offset');
  Check(TAddress(@CoreStatus.LastAudioResult)-TAddress(@CoreStatus) = 116, 'Audio HRESULT offset');
  Check(TAddress(@CoreStatus.AnalysisMode)-TAddress(@CoreStatus) = 120, 'Analysis mode offset');
  Check(TAddress(@CoreStatus.AnalysisDrops)-TAddress(@CoreStatus) = 124, 'Analysis drops offset');
  Check((SizeOf(Catalog) = 32) and (SizeOf(Info) = 48), 'Catalog/effect sizes');
  Check((SizeOf(Parameter) = 48) and (SizeOf(Palette) = 32), 'Parameter/palette sizes');
  Check((SizeOf(Selection) = 48) and (SizeOf(Batch) = 32) and (SizeOf(Values[0]) = 16), 'Request/value sizes');
  Check(SizeOf(Status) = 96, 'Effect status size');
  Check(TAddress(@Selection.Seed)-TAddress(@Selection) = 32, 'Selection seed offset');
  Check(TAddress(@Selection.ExpectedRevision)-TAddress(@Selection) = 40, 'Selection revision offset');
  Check(TAddress(@Batch.ExpectedRevision)-TAddress(@Batch) = 16, 'Batch revision offset');
  Check(TAddress(@Values[0].Value)-TAddress(@Values[0]) = 8, 'Float value offset');
  Check(TAddress(@Parameter.Minimum)-TAddress(@Parameter) = 24, 'Parameter float offset');
  Check(TAddress(@Status.RequestedSerial)-TAddress(@Status) = 48, 'Effect serial offset');
  Check(TAddress(@Status.Seed)-TAddress(@Status) = 72, 'Effect seed offset');
  Check(TAddress(@Status.AppliedTime)-TAddress(@Status) = 80, 'Signed applied time offset');
  Check(SizeOf(Name[0]) = 2, 'UTF-16 code unit');
  Path := WideString(ExpandFileName(ParamStr(1)));
  Module := LoadLibraryExW(PWideChar(Path), 0, $00001100);
  if Module = 0 then RaiseLastOSError;
  CanUnload := nil;
  try
    GetClass := TZPAudVizDllGetClassObject(GetProcAddress(Module, ZPAUDVIZ_GET_CLASS_OBJECT));
    CanUnload := TZPAudVizDllCanUnloadNow(GetProcAddress(Module, ZPAUDVIZ_CAN_UNLOAD_NOW));
    Check(Assigned(GetClass) and Assigned(CanUnload), 'Typed DLL exports');
    OleCheck(GetClass(CLSID_ZPAudViz, IClassFactory, Factory));
    Check(CanUnload() = S_FALSE, 'Factory retains DLL');
    OleCheck(Factory.CreateInstance(nil, IUnknown, Instance));
    OleCheck(Instance.QueryInterface(IID_IZPAudVizControl, Control));
    OleCheck(Instance.QueryInterface(IID_IZPAudVizEffects, Effects));
    ControlIdentity := Control as IUnknown;
    EffectsIdentity := Effects as IUnknown;
    Check(ControlIdentity = EffectsIdentity, 'COM identity');
    ZPAudVizInitCapabilities(Caps);
    OleCheck(Control.GetCapabilities(Caps));
    Check((Caps.Flags and ZP_CAP_CPU_FALLBACK) <> 0, 'Core capability constants');
    ZPAudVizDefaultConfiguration(Config);
    Check((Config.Size = 80) and (Config.Seed = 1) and (Config.ResolutionLimit = ZP_RESOLUTION_1440P), 'Configuration defaults');
    Config.Seed := ZP_EFFECT_ANY_REVISION;
    OleCheck(Control.SetConfiguration(Config));
    ZPAudVizInitStatus(CoreStatus);
    OleCheck(Control.GetStatus(CoreStatus));
    Check((CoreStatus.Width = 1920) and (CoreStatus.Height = 1080), 'Core configuration vtable');
    OleCheck(Instance.QueryInterface(IID_IZPAudVizViewport, Viewport));
    OleCheck(Viewport.SetViewportSize(321, 179));
    OleCheck(Control.GetStatus(CoreStatus));
    Check((CoreStatus.Width = 321) and (CoreStatus.Height = 179), 'Viewport vtable and physical size');
    ZPAudVizInitEffectStatus(Status);
    OleCheck(Effects.GetEffectStatus(Status));
    Check(Status.Seed = ZP_EFFECT_ANY_REVISION, 'Full unsigned configuration seed bits');
    ZPAudVizInitEffectCatalogInfo(Catalog);
    OleCheck(Effects.GetCatalog(Catalog));
    Check(Catalog.Count >= 1, 'Enumerable catalog');
    OleCheck(ZPAudVizReadEffectName(Effects, 0, DisplayName));
    Check(DisplayName <> '', 'Host name lookup');
    EffectID := 0;
    ParameterCount := 0;
    for Index := 0 to Catalog.Count-1 do
    begin
      ZPAudVizInitEffectInfo(Info);
      Check(Effects.GetEffect(Index, Info, nil, 0, Required) = HResult($8007007A), 'Name size query');
      Check((Info.ID = 0) and (Required > 1) and (Required <= 128), 'No partial metadata');
      OleCheck(Effects.GetEffect(Index, Info, @Name[0], 128, Required));
      Check((Info.Flags and ZP_EFFECT_READY) <> 0, 'Effect ready flag');
      Check(Name[Required-1] = #0, 'UTF-16 terminator');
      { Presets need not expose a palette. Exercise the remaining calls on an
        effect whose advertised controls fit the buffers in this probe. }
      if (Info.ParameterCount > 0) and (Info.ParameterCount <= Cardinal(Length(Values)))
        and (Info.PaletteCount >= 3) then
      begin
        EffectID := Info.ID;
        ParameterCount := Info.ParameterCount;
      end;
    end;
    Check(EffectID <> 0, 'Enumerated an effect with a palette');
    ZPAudVizInitEffectParameterInfo(Parameter);
    OleCheck(Effects.GetParameter(EffectID, 0, Parameter, @Name[0], 128, Required));
    Check(Parameter.ValueType <= ZP_EFFECT_INTEGER, 'Parameter type constants');
    ZPAudVizInitEffectPaletteInfo(Palette);
    OleCheck(Effects.GetPalette(EffectID, 2, Palette, @Name[0], 128, Required));
    Check(Palette.ParameterID <> 0, 'Palette parameter ID');
    HighSeed := ZP_EFFECT_ANY_REVISION;
    Dec(HighSeed);
    ZPAudVizInitEffectSelection(Selection);
    Selection.EffectID := EffectID;
    Selection.SeedPolicy := ZP_EFFECT_SEED_EXPLICIT;
    Selection.Seed := HighSeed;
    Check(Effects.SelectEffect(Selection, Serial) = ZP_S_OPERATION_PENDING, 'Queued selection HRESULT');
    Check(Serial = 1, '64-bit serial output');
    ZPAudVizInitEffectStatus(Status);
    OleCheck(Effects.GetEffectStatus(Status));
    Check((Status.Seed = HighSeed) and (Status.RequestedID = EffectID) and (Status.ActiveID = 0), 'Explicit high-bit seed and stopped status');
    Check((Status.Flags and ZP_EFFECT_PENDING) <> 0, 'Pending flag');
    Revision := 99;
    Check(Effects.GetParameters(EffectID, Revision, nil, 0, Required) = HResult($8007007A), 'Value count query');
    Check(Revision = 99, 'No partial revision');
    OleCheck(Effects.GetParameters(EffectID, Revision, @Values[0], 8, Required));
    Check((Required = ParameterCount) and (Revision = Serial), 'Values and revision');
    ZPAudVizInitEffectParameterBatch(Batch);
    Batch.EffectID := EffectID; Batch.Count := 1; Batch.ExpectedRevision := Revision;
    Values[0].Value := Parameter.DefaultValue;
    Check(Effects.SetParameters(Batch, @Values[0], Serial) = ZP_S_OPERATION_PENDING, 'Atomic parameter batch');
    Check(Serial = 2, 'Batch serial');
    Check(Effects.SetParameters(Batch, @Values[0], Serial) = ZP_E_EFFECT_STALE, 'Stale batch HRESULT');
    Check(Effects.ResetDefaults(EffectID, ZP_EFFECT_ANY_REVISION, Serial) = ZP_E_EFFECT_STALE, 'Reset requires exact revision');
    Check(Effects.ResetDefaults(EffectID, 2, Serial) = ZP_S_OPERATION_PENDING, '64-bit revision by value');
    Check(Serial = 3, 'Reset serial');
    ZPAudVizInitEffectSelection(Selection);
    Check(Effects.SelectEffect(Selection, Serial) = ZP_S_OPERATION_PENDING, 'ANY_REVISION after mutations');
    OleCheck(Instance.QueryInterface(IID_IZPAudVizSettings, Settings));
    Check((SizeOf(Snapshot) = 176) and (SizeOf(Edit) = 24) and (SizeOf(Change) = 24), 'Settings ABI sizes');
    ZPAudVizInitSettingsSnapshot(Snapshot);
    OleCheck(Settings.ReadSettings(0, Snapshot));
    Check((Snapshot.EffectID = Snapshot.StartupID) and (Snapshot.Count > 0), 'Read saved tuning');
    ZPAudVizInitSettingsEdit(Edit);
    Edit.Field := ZP_SETTINGS_RATE; Edit.First := 30000; Edit.Second := 1001;
    ZPAudVizInitSettingsResult(Change);
    OleCheck(Settings.CommitSettings(Snapshot.Revision, 1, @Edit, Change));
    Check(Change.Flags = ZP_SETTINGS_RATE, 'Committed exact rate');
    OleCheck(Settings.RefreshSettings(Change));
    Check(Settings.RefreshSettings(Change) = S_FALSE, 'Idempotent refresh');
    Settings := nil;
    Viewport := nil; Effects := nil; Control := nil; Instance := nil;
    ControlIdentity := nil; EffectsIdentity := nil; Factory := nil;
    for UnloadPoll := 1 to 5000 do
    begin
      if CanUnload() = S_OK then Break;
      Sleep(2);
    end;
    Check(CanUnload() = S_OK, 'Clean unload');
    Writeln('PASS: standalone target binding, all layouts/methods, ', Catalog.Count, ' effects, UTF-16, unsigned seed bits, revisions and unload');
  finally
    Settings := nil; Viewport := nil; Effects := nil; Control := nil; Instance := nil;
    ControlIdentity := nil; EffectsIdentity := nil; Factory := nil;
    if Assigned(CanUnload) then
      if CanUnload() = S_OK then FreeLibrary(Module);
  end;
end;

begin
  try
    OleCheck(CoInitializeEx(nil, COINIT_MULTITHREADED));
    try
      Run;
    finally
      CoUninitialize;
    end;
  except
    on E: Exception do begin Writeln('FAIL: ', E.Message); Halt(1); end;
  end;
end.
