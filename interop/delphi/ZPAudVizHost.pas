unit ZPAudVizHost;

{ Registered COM activation and effect name lookup for Win32 and Win64.
  The host supplies its normal DirectShow declarations for IBaseFilter and IPin. }
interface

uses
{$IFDEF WIN64}
  Winapi.Windows, Winapi.ActiveX, ZPAudViz64;
{$ELSE}
  Windows, ActiveX, ZPAudViz32;
{$ENDIF}

{ Request IID_IBaseFilter to add the result to a graph. The caller initializes COM. }
function ZPAudVizCreateFilter(const IID: TGUID; out Obj): HResult;
function ZPAudVizReadEffectName(const Effects: IZPAudVizEffects; Index: Cardinal;
  out Name: WideString): HResult;

implementation

function ZPAudVizCreateFilter(const IID: TGUID; out Obj): HResult;
begin
  Result := CoCreateInstance(CLSID_ZPAudViz, nil, CLSCTX_INPROC_SERVER, IID, Obj);
end;

function ZPAudVizReadEffectName(const Effects: IZPAudVizEffects; Index: Cardinal;
  out Name: WideString): HResult;
var
  Info: TZPEffectInfo;
  Required, Capacity: Cardinal;
  Buffer: WideString;
begin
  Name := '';
  if Effects = nil then
  begin
    Result := E_POINTER;
    Exit;
  end;
  ZPAudVizInitEffectInfo(Info);
  Required := 0;
  Result := Effects.GetEffect(Index, Info, nil, 0, Required);
  if Result <> HResult($8007007A) then Exit;
  if (Required = 0) or (Required > MaxInt div SizeOf(WideChar)) then
  begin
    Result := E_UNEXPECTED;
    Exit;
  end;
  Capacity := Required;
  SetLength(Buffer, Capacity);
  Result := Effects.GetEffect(Index, Info, PWideChar(Buffer), Capacity, Required);
  if Result >= 0 then
  begin
    if (Required = 0) or (Required > Capacity) then
    begin
      Result := E_UNEXPECTED;
      Exit;
    end;
    SetLength(Buffer, Required - 1);
    Name := Buffer;
  end;
end;

end.
