program EffectsProbe;

{$APPTYPE CONSOLE}

uses Windows, ActiveX, SysUtils, ComObj, ProbePreferences, ZPAudVizControl, ZPAudVizEffects;

type
{$IFDEF WIN64}
  TProbeUInt = UInt64;
{$ELSE}
  TProbeUInt = Cardinal;
{$ENDIF}
  TGetClassObject = function(const ClassID, InterfaceID: TGUID; var Obj): HResult; stdcall;
  TCanUnloadNow = function: HResult; stdcall;

procedure Check(Value: Boolean; const Text: string);
begin
  if not Value then raise Exception.Create(Text);
end;

procedure Run;
var
  Module: HMODULE;
  UnloadPoll: Integer;
  Path: WideString;
  GetClass: TGetClassObject;
  CanUnload: TCanUnloadNow;
  Factory: IClassFactory;
  Instance, OldIdentity, NewIdentity: IUnknown;
  Control: IZPAudVizControl;
  Effects: IZPAudVizEffects;
  Catalog: TZPEffectCatalogInfo;
  Info: TZPEffectInfo;
  Parameter: TZPEffectParameterInfo;
  Palette: TZPEffectPaletteInfo;
  Selection: TZPEffectSelection;
  Batch: TZPEffectParameterBatch;
  Status: TZPEffectStatus;
  Config: TZPAudVizConfiguration;
  Values: array[0..7] of TZPEffectParameterValue;
  Name: array[0..127] of WideChar;
  Required: Cardinal;
  Serial, Revision: Int64;
begin
  Check(ParamCount = 1, 'EffectsProbe <absolute DLL path>');
  Check((SizeOf(Catalog) = 32) and (SizeOf(Info) = 48), 'Catalog/effect sizes');
  Check((SizeOf(Parameter) = 48) and (SizeOf(Palette) = 32), 'Parameter/palette sizes');
  Check((SizeOf(Selection) = 48) and (SizeOf(Batch) = 32) and (SizeOf(Values[0]) = 16), 'Request sizes');
  Check(SizeOf(Status) = 96, 'Status size');
  Check(TProbeUInt(@Selection.Seed) - TProbeUInt(@Selection) = 32, 'Selection seed offset');
  Check(TProbeUInt(@Status.RequestedSerial) - TProbeUInt(@Status) = 48, 'Serial offset');
  Check(TProbeUInt(@Status.AppliedTime) - TProbeUInt(@Status) = 80, 'Applied time offset');
  Path := WideString(ExpandFileName(ParamStr(1)));
  Module := LoadLibraryExW(PWideChar(Path), 0, $00001100);
  if Module = 0 then RaiseLastOSError;
  try
    GetClass := TGetClassObject(GetProcAddress(Module, 'DllGetClassObject'));
    CanUnload := TCanUnloadNow(GetProcAddress(Module, 'DllCanUnloadNow'));
    Check(Assigned(GetClass) and Assigned(CanUnload), 'Exports');
    OleCheck(GetClass(CLSID_ZPAudViz, IClassFactory, Factory));
    OleCheck(Factory.CreateInstance(nil, IUnknown, Instance));
    OleCheck(Instance.QueryInterface(IID_IZPAudVizControl, Control));
    OleCheck(Instance.QueryInterface(IID_IZPAudVizEffects, Effects));
    OldIdentity := Control as IUnknown;
    NewIdentity := Effects as IUnknown;
    Check(OldIdentity = NewIdentity, 'COM identity');
    DefaultConfiguration(Config);
    Config.Seed := 777;
    OleCheck(Control.SetConfiguration(Config));
    FillChar(Catalog, SizeOf(Catalog), 0);
    Catalog.Size := SizeOf(Catalog); Catalog.Version := 1;
    OleCheck(Effects.GetCatalog(Catalog));
    Check(Catalog.Count >= 1, 'Available catalog');
    FillChar(Info, SizeOf(Info), 0); Info.Size := SizeOf(Info); Info.Version := 1;
    Check(Effects.GetEffect(0, Info, nil, 0, Required) = HResult($8007007A), 'Required UTF16 length');
    Check((Required > 1) and (Info.ID = 0), 'No partial metadata');
    OleCheck(Effects.GetEffect(0, Info, @Name[0], 128, Required));
    Check((Info.ID = 1) and (Name[Required-1] = #0), 'Ribbon identity/terminator');
    FillChar(Parameter, SizeOf(Parameter), 0); Parameter.Size := SizeOf(Parameter); Parameter.Version := 1;
    OleCheck(Effects.GetParameter(1, 0, Parameter, @Name[0], 128, Required));
    Check((Parameter.ID = 1) and (Parameter.DefaultValue = 1), 'Parameter descriptor');
    FillChar(Palette, SizeOf(Palette), 0); Palette.Size := SizeOf(Palette); Palette.Version := 1;
    OleCheck(Effects.GetPalette(1, 2, Palette, @Name[0], 128, Required));
    Check(Palette.ParameterID = 3, 'Palette descriptor');
    FillChar(Selection, SizeOf(Selection), 0); Selection.Size := SizeOf(Selection); Selection.Version := 1;
    Selection.EffectID := 1; Selection.Quality := 1; Selection.TransitionMilliseconds := 1500;
    Selection.SeedPolicy := ZP_EFFECT_SEED_EXPLICIT; Selection.Seed := 55;
    OleCheck(Effects.SelectEffect(Selection, Serial));
    Check(Serial = 1, 'Selection serial');
    FillChar(Status, SizeOf(Status), 0); Status.Size := SizeOf(Status); Status.Version := 1;
    OleCheck(Effects.GetEffectStatus(Status));
    Check((Status.ActiveID = 0) and (Status.RequestedID = 1) and (Status.Seed = 55), 'Stopped pending status');
    Check((Status.Flags and ZP_EFFECT_PENDING) <> 0, 'Pending flag');
    Revision := 99;
    Check(Effects.GetParameters(1, Revision, nil, 0, Required) = HResult($8007007A), 'Parameter count query');
    Check(Revision = 99, 'No partial revision');
    OleCheck(Effects.GetParameters(1, Revision, @Values[0], 8, Required));
    Check((Revision = 1) and (Required = 3), 'Parameter values/revision');
    FillChar(Batch, SizeOf(Batch), 0); Batch.Size := SizeOf(Batch); Batch.Version := 1;
    Batch.EffectID := 1; Batch.Count := 1; Batch.ExpectedRevision := Revision;
    Values[0].Value := 0.75;
    OleCheck(Effects.SetParameters(Batch, @Values[0], Serial));
    Check(Serial = 2, 'Atomic batch serial');
    Check(Effects.SetParameters(Batch, @Values[0], Serial) = ZP_E_EFFECT_STALE, 'Stale update');
    Selection.EffectID := $FFFFFFFF; Selection.ExpectedRevision := -1;
    Check(Effects.SelectEffect(Selection, Serial) = ZP_E_EFFECT_NOT_AVAILABLE, 'Unknown effect rejected');
    OleCheck(Effects.ResetDefaults(1, 2, Serial));
    Check(Serial = 3, 'Defaults serial');
    Effects := nil; Control := nil; Instance := nil;
    OldIdentity := nil; NewIdentity := nil; Factory := nil;
    for UnloadPoll := 1 to 5000 do
    begin
      if CanUnload() = S_OK then Break;
      Sleep(2);
    end;
    Check(CanUnload() = S_OK, 'Unload after effect interface release');
  finally
    Effects := nil; Control := nil; Instance := nil;
    OldIdentity := nil; NewIdentity := nil; Factory := nil;
    FreeLibrary(Module);
  end;
end;

begin
  CoInitializeEx(nil, COINIT_MULTITHREADED);
  try
    try
      Run;
      Writeln('PASS: Delphi effects records, buffers, identity, revisions and v1 compatibility');
    except
      on E: Exception do begin Writeln('FAIL: ', E.Message); Halt(1); end;
    end;
  finally
    CoUninitialize;
  end;
end.
