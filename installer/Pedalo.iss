; Built by the CMake target "installer", which passes the paths and the version.
#define AppName "Pedalo"

[Setup]
; Never change the AppId: it is how an update recognises the installed version.
AppId={{6B1F0C52-9A7E-4E0B-8C39-2D5E7A41F3B6}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppName}
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
DisableDirPage=auto
; For this user only by default, so no administrator rights are needed.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#Output}
OutputBaseFilename={#AppName}-{#AppVersion}-Setup
SetupIconFile=..\assets\icon.ico
UninstallDisplayIcon={app}\{#AppName}.exe
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes

[Languages]
Name: "korean"; MessagesFile: "compiler:Languages\Korean.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
korean.CloseToUninstall=Pedalo가 실행 중입니다. 종료하고 제거할까요?
english.CloseToUninstall=Pedalo is running. Close it and uninstall?
korean.CloseToInstall=Pedalo가 실행 중입니다. 종료하고 설치할까요? 지금 세션은 저장됩니다.
english.CloseToInstall=Pedalo is running. Close it and install? The current session is saved.
korean.CloseFirst=Pedalo가 실행 중입니다. 종료한 뒤 다시 시도해 주세요.
english.CloseFirst=Pedalo is running. Please close it, then try again.
korean.StillRunning=Pedalo가 종료되지 않았습니다. 직접 종료한 뒤 다시 제거해 주세요.
english.StillRunning=Pedalo didn't close. Please close it yourself, then uninstall again.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#AppExe}"; DestDir: "{app}"; DestName: "{#AppName}.exe"; Flags: ignoreversion
Source: "{#Notices}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\PRIVACY.md"; DestDir: "{app}"; DestName: "PRIVACY.txt"; Flags: ignoreversion
; Free plug-ins by others, under their own licences: see cmake/Plugins.cmake
Source: "{#Plugins}\*"; DestDir: "{app}\Plugins"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; What an older version brought and this one doesn't
Type: filesandordirs; Name: "{app}\Plugins"

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppName}.exe"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppName}.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppName}.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

; Presets and settings in %APPDATA%\Pedalo are the user's work, so uninstalling leaves them alone.

[Code]
// Asks every Pedalo that runs from this folder to close, and returns how many there are.
function CloseRunning(Close: Boolean): Integer;
var
  Locator, Services, Processes, Process: Variant;
  I, ResultCode: Integer;
begin
  Result := 0;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Services := Locator.ConnectServer('.', 'root\cimv2');
    Processes := Services.ExecQuery('SELECT ProcessId, ExecutablePath FROM Win32_Process WHERE Name = "{#AppName}.exe"');
    for I := 0 to Processes.Count - 1 do
    begin
      Process := Processes.ItemIndex(I);
      if not VarIsNull(Process.ExecutablePath) then
        if CompareText(Process.ExecutablePath, ExpandConstant('{app}\{#AppName}.exe')) = 0 then
        begin
          Result := Result + 1;
          if Close then // without /F: like pressing its close button, so the session is saved
            Exec(ExpandConstant('{sys}\taskkill.exe'), '/PID ' + IntToStr(Process.ProcessId), '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
        end;
    end;
  except
    Log('Could not look for running copies: ' + GetExceptionMessage);
  end;
end;

// An open dialog closes first and the app after it, so keep asking. The app ends within 10 seconds.
function CloseAll(): Boolean;
var
  Tries: Integer;
begin
  Result := True;
  for Tries := 1 to 20 do
  begin
    if CloseRunning(True) = 0 then
      Exit;
    Sleep(750);
  end;
  Result := False;
end;

// Windows' own way of closing apps (CloseApplications) asks only once, and gives up if a dialog was open.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if CloseRunning(False) = 0 then
    Exit;
  if SuppressibleMsgBox(CustomMessage('CloseToInstall'), mbConfirmation, MB_OKCANCEL, IDOK) <> IDOK then
    Result := CustomMessage('CloseFirst')
  else if not CloseAll() then
    Result := CustomMessage('CloseFirst');
end;

// The app started this setup to update itself and has closed: open it again, also when the update failed.
procedure DeinitializeSetup();
var
  App: String;
  ResultCode: Integer;
begin
  if ExpandConstant('{param:relaunch|0}') <> '1' then
    Exit;
  try
    App := ExpandConstant('{app}\{#AppName}.exe');
    if FileExists(App) and (CloseRunning(False) = 0) then
      ExecAsOriginalUser(App, '', '', SW_SHOWNORMAL, ewNoWait, ResultCode);
  except
    Log('Could not open the app again: ' + GetExceptionMessage);
  end;
end;

function InitializeUninstall(): Boolean;
begin
  Result := True;
  if CloseRunning(False) = 0 then
    Exit;
  if SuppressibleMsgBox(CustomMessage('CloseToUninstall'), mbConfirmation, MB_OKCANCEL, IDOK) <> IDOK then
    Result := False
  else if not CloseAll() then
  begin
    SuppressibleMsgBox(CustomMessage('StillRunning'), mbError, MB_OK, IDOK);
    Result := False;
  end;
end;
