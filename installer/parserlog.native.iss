#define MyAppName "parserlog.native"
#define MyAppPublisher "parserlog.native"
#define MyAppURL "https://github.com/zhenyatnk/parserlog.native"
#define MyAppExeName "parserlog.native_cli.exe"

#ifndef MyAppVersion
  #define MyAppVersion "0.0.0"
#endif
#ifndef MyAppIdLine
  #define MyAppIdLine "AppId={{A6F5C0E2-4C1D-4B7A-9C2E-2D3B7F6A9E01}"
#endif
#ifndef MyArchSuffix
  #define MyArchSuffix "x64"
#endif
#ifndef MyArchitecturesAllowed
  #define MyArchitecturesAllowed "x64compatible"
#endif
#ifndef MyArchitecturesInstallIn64BitModeLine
  #define MyArchitecturesInstallIn64BitModeLine "ArchitecturesInstallIn64BitMode=x64compatible"
#endif
#ifndef MySourceDir
  #define MySourceDir "publish-x64"
#endif

[Setup]
{#MyAppIdLine}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
OutputBaseFilename=parserlog.native-{#MyAppVersion}-{#MyArchSuffix}-setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed={#MyArchitecturesAllowed}
{#MyArchitecturesInstallIn64BitModeLine}
UninstallDisplayIcon={app}\{#MyAppExeName}
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ChangesEnvironment=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "{#MySourceDir}\parserlog.native_cli.exe"; DestDir: "{app}"; Flags: ignoreversion

[Code]
const
  EnvKeyCurrentUser = 'Environment';
  EnvKeyLocalMachine = 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment';

function NormalizePathEntry(const Entry: String): String;
var
  S: String;
begin
  S := Trim(Entry);
  if (Length(S) >= 2) and (S[1] = '"') and (S[Length(S)] = '"') then
    S := Copy(S, 2, Length(S) - 2);
  while (Length(S) > 0) and (S[Length(S)] = '\') do
    Delete(S, Length(S), 1);
  Result := S;
end;

function SamePathEntry(const A, B: String): Boolean;
begin
  Result := CompareText(NormalizePathEntry(A), NormalizePathEntry(B)) = 0;
end;

function PathContains(const Value, Dir: String): Boolean;
var
  Rest, Part: String;
  P: Integer;
begin
  Result := False;
  Rest := Value;
  repeat
    P := Pos(';', Rest);
    if P > 0 then
    begin
      Part := Copy(Rest, 1, P - 1);
      Rest := Copy(Rest, P + 1, Length(Rest) - P);
    end
    else
    begin
      Part := Rest;
      Rest := '';
    end;
    if SamePathEntry(Part, Dir) then
    begin
      Result := True;
      Exit;
    end;
  until P = 0;
end;

function RemovePathEntry(const Value, Dir: String): String;
var
  Rest, Part: String;
  P: Integer;
  First: Boolean;
begin
  Result := '';
  First := True;
  Rest := Value;
  repeat
    P := Pos(';', Rest);
    if P > 0 then
    begin
      Part := Copy(Rest, 1, P - 1);
      Rest := Copy(Rest, P + 1, Length(Rest) - P);
    end
    else
    begin
      Part := Rest;
      Rest := '';
    end;
    if not SamePathEntry(Part, Dir) then
    begin
      if not First then
        Result := Result + ';';
      Result := Result + Part;
      First := False;
    end;
  until P = 0;
end;

function GetPathRegistryRoot: Integer;
begin
  if IsAdminInstallMode then
    Result := HKLM
  else
    Result := HKCU;
end;

function GetPathRegistryKey: String;
begin
  if IsAdminInstallMode then
    Result := EnvKeyLocalMachine
  else
    Result := EnvKeyCurrentUser;
end;

procedure AddAppDirToPath;
var
  Root: Integer;
  Key, AppDir, Value, NewValue: String;
begin
  Root := GetPathRegistryRoot;
  Key := GetPathRegistryKey;
  AppDir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));

  if not RegQueryStringValue(Root, Key, 'Path', Value) then
    Value := '';

  if PathContains(Value, AppDir) then
    Exit;

  if Value = '' then
    NewValue := AppDir
  else if Value[Length(Value)] = ';' then
    NewValue := Value + AppDir
  else
    NewValue := Value + ';' + AppDir;

  if not RegWriteExpandStringValue(Root, Key, 'Path', NewValue) then
    MsgBox('Could not add the installation directory to PATH. Add it manually: ' + AppDir, mbError, MB_OK);
end;

procedure RemoveAppDirFromRegistryPath(Root: Integer; const Key, AppDir: String);
var
  Value, NewValue: String;
begin
  if not RegQueryStringValue(Root, Key, 'Path', Value) then
    Exit;

  NewValue := RemovePathEntry(Value, AppDir);
  if NewValue = Value then
    Exit;

  RegWriteExpandStringValue(Root, Key, 'Path', NewValue);
end;

procedure RemoveAppDirFromPath;
var
  AppDir: String;
begin
  AppDir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  RemoveAppDirFromRegistryPath(HKCU, EnvKeyCurrentUser, AppDir);
  RemoveAppDirFromRegistryPath(HKLM, EnvKeyLocalMachine, AppDir);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    AddAppDirToPath;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    RemoveAppDirFromPath;
end;
