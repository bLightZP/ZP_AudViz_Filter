unit ProbePreferences;

interface

implementation

uses Windows, SysUtils;

function OverrideUserKey(Key, Replacement: HKEY): Longint; stdcall;
  external 'advapi32.dll' name 'RegOverridePredefKey';
function DeleteTestTree(Key: HKEY; Name: PWideChar): Longint; stdcall;
  external 'advapi32.dll' name 'RegDeleteTreeW';

var
  Profile: HKEY;
  ProfileName: WideString;

procedure CheckRegistry(Code: Longint);
begin
  if Code <> ERROR_SUCCESS then
    raise EOSError.Create(SysErrorMessage(Code));
end;

procedure StartProfile;
var
  Pref: HKEY;
  Disposition: DWORD;
begin
  ProfileName := 'Software\ZPAudVizDelphiProbe-' + IntToStr(GetCurrentProcessId);
  CheckRegistry(RegCreateKeyExW(HKEY_CURRENT_USER, PWideChar(ProfileName), 0, nil,
    REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nil, Profile, @Disposition));
  try
    CheckRegistry(RegCreateKeyExW(Profile, 'Software\Inmatrix\ZPAudViz', 0, nil,
      REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nil, Pref, @Disposition));
    RegCloseKey(Pref);
    CheckRegistry(OverrideUserKey(HKEY_CURRENT_USER, Profile));
  except
    RegCloseKey(Profile);
    DeleteTestTree(HKEY_CURRENT_USER, PWideChar(ProfileName));
    raise;
  end;
end;

initialization
  StartProfile;
finalization
  OverrideUserKey(HKEY_CURRENT_USER, 0);
  RegCloseKey(Profile);
  DeleteTestTree(HKEY_CURRENT_USER, PWideChar(ProfileName));
end.
