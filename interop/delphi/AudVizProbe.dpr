program AudVizProbe;

{$APPTYPE CONSOLE}

uses Windows, ActiveX, SysUtils, ComObj, ZPAudVizControl;

type
{$IFDEF WIN64}
  TProbeUInt = UInt64;
{$ELSE}
  TProbeUInt = Cardinal;
{$ENDIF}
  TGetClassObject = function(const ClassID, InterfaceID: TGUID; var Obj): HResult; stdcall;
  TCanUnloadNow = function: HResult; stdcall;

procedure Check(Value: Boolean; const MessageText: string);
begin
  if not Value then raise Exception.Create(MessageText);
end;

procedure Run;
var
  Module: HMODULE;
  UnloadPoll: Integer;
  Path: WideString;
  GetClass: TGetClassObject;
  CanUnload: TCanUnloadNow;
  Factory: IClassFactory;
  Instance: IUnknown;
  Control: IZPAudVizControl;
  Caps: TZPAudVizCapabilities;
  Config: TZPAudVizConfiguration;
  Status: TZPAudVizStatus;
begin
  Check(ParamCount = 1, 'Usage: AudVizProbe <absolute DLL path>');
  Check(SizeOf(Caps) = 32, 'Capabilities ABI size');
  Check(SizeOf(Config) = 80, 'Configuration ABI size');
  Check(SizeOf(Status) = 128, 'Status ABI size');
  Check(TProbeUInt(@Status.LastAudioResult) - TProbeUInt(@Status) = 116, 'Audio result ABI offset');
  Check(TProbeUInt(@Status.AnalysisMode) - TProbeUInt(@Status) = 120, 'Analysis mode ABI offset');
  Check(TProbeUInt(@Status.AnalysisDrops) - TProbeUInt(@Status) = 124, 'Analysis drops ABI offset');
  Path := WideString(ExpandFileName(ParamStr(1)));
  Module := LoadLibraryExW(PWideChar(Path), 0, $00001100);
  if Module = 0 then RaiseLastOSError;
  try
    GetClass := TGetClassObject( GetProcAddress(Module, 'DllGetClassObject'));
    CanUnload := TCanUnloadNow( GetProcAddress(Module, 'DllCanUnloadNow'));
    Check(Assigned(GetClass) and Assigned(CanUnload), 'DLL exports');
    OleCheck(GetClass(CLSID_ZPAudViz, IClassFactory, Factory));
    try
      Check(CanUnload() = S_FALSE, 'Factory must retain DLL');
      OleCheck(Factory.CreateInstance(nil, IUnknown, Instance));
      try
        OleCheck(Instance.QueryInterface(IID_IZPAudVizControl, Control));
        try
          FillChar(Caps, SizeOf(Caps), 0);
          Caps.Size := SizeOf(Caps);
          Caps.Version := ZP_ABI_VERSION;
          OleCheck(Control.GetCapabilities(Caps));
          Check((Caps.Flags and ZP_CAP_AUDIO_ANALYSIS) <> 0, 'Analysis capability ABI');
          Check((Caps.Flags and ZP_CAP_CPU_FALLBACK) <> 0, 'CPU fallback capability ABI');
          DefaultConfiguration(Config);
          Config.Width := 2560;
          Config.Height := 1440;
          Config.FpsNumerator := 60000;
          Config.FpsDenominator := 1001;
          OleCheck(Control.SetConfiguration(Config));
          FillChar(Status, SizeOf(Status), 0);
          Status.Size := SizeOf(Status);
          Status.Version := ZP_ABI_VERSION;
          OleCheck(Control.GetStatus(Status));
          Check((Status.Width = 2560) and (Status.Height = 1440), 'Configuration vtable/record');
          Check((Status.AnalysisMode = ZP_ANALYSIS_INACTIVE) and (Status.AnalysisDrops = 0), 'Inactive analysis status ABI');
          Check((Status.FpsNumerator = 60000) and (Status.FpsDenominator = 1001), 'Rational FPS ABI');
          Check(Caps.DefaultResolutionLimit = ZP_RESOLUTION_1440P, 'Default resolution cap ABI');
          Config.Width := 3840;
          Config.Height := 2160;
          OleCheck(Control.SetConfiguration(Config));
          OleCheck(Control.GetStatus(Status));
          Check((Status.Width = 2560) and (Status.Height = 1440), 'Default 1440p cap');
          Config.ResolutionLimit := ZP_RESOLUTION_4K;
          OleCheck(Control.SetConfiguration(Config));
          OleCheck(Control.GetStatus(Status));
          Check((Status.Width = 3840) and (Status.Height = 2160) and
            (Status.ResolutionLimit = ZP_RESOLUTION_4K), '4K opt-in ABI');
        finally
          Control := nil;
        end;
      finally
        Instance := nil;
      end;
    finally
      Factory := nil;
    end;
    for UnloadPoll := 1 to 5000 do
    begin
      if CanUnload() = S_OK then Break;
      Sleep(2);
    end;
    Check(CanUnload() = S_OK, 'All objects released before FreeLibrary');
    Writeln('PASS: Delphi ABI, factory, configure, status, release, unload');
  finally
    FreeLibrary(Module);
  end;
end;

begin
  try
    OleCheck(CoInitialize(nil));
    try
      Run;
    finally
      CoUninitialize;
    end;
  except
    on E: Exception do
    begin
      Writeln('FAIL: ', E.Message);
      Halt(1);
    end;
  end;
end.
