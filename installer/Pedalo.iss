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
korean.StillRunning=Pedalo가 종료되지 않았습니다. 직접 종료한 뒤 다시 제거해 주세요.
english.StillRunning=Pedalo didn't close. Please close it yourself, then uninstall again.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#AppExe}"; DestDir: "{app}"; DestName: "{#AppName}.exe"; Flags: ignoreversion
Source: "{#Notices}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\PRIVACY.md"; DestDir: "{app}"; DestName: "PRIVACY.txt"; Flags: ignoreversion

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

function InitializeUninstall(): Boolean;
var
  Tries: Integer;
begin
  Result := True;
  if CloseRunning(False) = 0 then
    Exit;
  if SuppressibleMsgBox(CustomMessage('CloseToUninstall'), mbConfirmation, MB_OKCANCEL, IDOK) <> IDOK then
  begin
    Result := False;
    Exit;
  end;
  // An open dialog closes first and the app after it, so keep asking. The app ends within 10 seconds.
  for Tries := 1 to 20 do
  begin
    if CloseRunning(True) = 0 then
      Exit;
    Sleep(750);
  end;
  SuppressibleMsgBox(CustomMessage('StillRunning'), mbError, MB_OK, IDOK);
  Result := False;
end;
