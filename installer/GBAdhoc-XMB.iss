; GBAdhoc-XMB.iss -- the Windows installer for GBAdhoc XMB (Inno Setup 6.3 or later).
; Built by installer/build.sh, which stages the files and passes the version:
;   iscc /DAppVer=1.0.3 /DStage=<dir> /O<outdir> installer/GBAdhoc-XMB.iss
;   -> GBAdhoc-XMB-Setup-<AppVer>.exe
;
; What it does (docs/USB-LINK.md, "The installer"):
; - Per machine, in Program Files: GBAdhoc-XMB.exe, README.txt, LICENSE.txt, NOTICE.txt,
;   LICENSES\.  One UAC prompt.  A Start menu shortcut; a desktop shortcut if ticked.
;   GBAdhoc XMB in Settings > Apps, publisher "GBAdhoc", with its icon and version.
; - The USB driver for GBAdhoc Link (task "usbdriver", ticked, Windows 8 or later): runs the
;   app's own driver step, already elevated, so there is one implementation (desktop/usbdrv.c):
;     GBAdhoc-XMB.exe --usb-driver install --if-missing --dir {tmp}\usbdrv --result ...
;   With the PSP plugged in it binds WinUSB at once; unplugged, libwdi stages the package in
;   the driver store (SetupCopyOEMInf) and Windows binds it the first time the PSP is plugged
;   in.  If it fails, setup says so and goes on: the app's Install driver button still works.
; - A running GBAdhoc XMB (any copy: the single-instance mutex) is closed first, after asking:
;   setup posts WM_APP + 6 to its window (desktop/host.c, WM_APP_QUIT) and waits for it.
; - Uninstall removes the program files and shortcuts, then offers to remove the USB driver
;   (only the package this app made, and its certificate:
;     GBAdhoc-XMB.exe --usb-driver uninstall --only-ours)
;   and the app's own folder, %LOCALAPPDATA%\GBAdhoc XMB (settings, cache, log, driver work
;   folders), for the user running the uninstaller.  Silent: the driver goes, the folder stays.
; - Upgrades: the same AppId installs over an earlier version in its folder, keeping the
;   tasks chosen; --if-missing leaves a driver that is already there alone.

#ifndef AppVer
  #define AppVer "0.0.0"
#endif
#ifndef Stage
  #define Stage "build\stage"
#endif
#define AppName "GBAdhoc XMB"
#define AppExe "GBAdhoc-XMB.exe"
#define RepoURL "https://github.com/ShoshinFauteux/GBAdhoc-XMB"

[Setup]
; never change the AppId: it is what makes a newer installer an upgrade of this one
AppId={{2F8D49E4-F2F1-4D19-92F2-CDFDF317E804}
AppName={#AppName}
AppVersion={#AppVer}
AppVerName={#AppName} {#AppVer}
AppPublisher=GBAdhoc
AppPublisherURL={#RepoURL}
AppSupportURL={#RepoURL}/issues
AppUpdatesURL={#RepoURL}/releases
AppCopyright=GBAdhoc. GPL-3.0-or-later (see LICENSE.txt)
VersionInfoVersion={#AppVer}.0
VersionInfoCompany=GBAdhoc
VersionInfoDescription={#AppName} Setup
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVer}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
UsePreviousAppDir=yes
UsePreviousTasks=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; WebView2, which the app needs, supports Windows 10 and 11
MinVersion=10.0
SetupIconFile={#Stage}\app.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=GBAdhoc-XMB-Setup-{#AppVer}
SetupLogging=yes
CloseApplications=yes
RestartApplications=no
; the same files get the same dates every build
TimeStampsInUTC=yes
TouchDate=2026-12-08
TouchTime=12:00

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked
Name: "usbdriver"; Description: "Install the USB driver for playing online over USB (Windows' own WinUSB, for the PSP in USB (via PC) mode only: USB ID 054C:01CF). Works with the PSP unplugged."; GroupDescription: "GBAdhoc Link:"; MinVersion: 6.2

[Files]
Source: "{#Stage}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\README.txt"; DestDir: "{app}"; Flags: ignoreversion isreadme
Source: "{#Stage}\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\NOTICE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\LICENSES\LGPL-2.1.txt"; DestDir: "{app}\LICENSES"; Flags: ignoreversion
Source: "{#Stage}\LICENSES\LGPL-3.0.txt"; DestDir: "{app}\LICENSES"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Comment: "Give each GBA, GB and GBC game its own XMB entry"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; never elevated: the app runs as the person who started setup
Filename: "{app}\{#AppExe}"; Description: "Start {#AppName}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[Code]
const
  APP_MUTEX = 'Local\GBAdhocXMB.Desktop';   { desktop/host.c: one copy at a time }
  APP_CLASS = 'GBAdhocXMB';                 { its window class }
  WM_APP_QUIT = $8006;                      { WM_APP + 6: desktop/host.c, pinned there }

var
  RemoveData: Boolean;

function AppRunning: Boolean;
begin
  Result := CheckForMutexes(APP_MUTEX);
end;

{ Close a running GBAdhoc XMB (after asking; in a silent run without asking).
  Who: 'Setup' or 'Uninstall'.  True when none runs any more. }
function CloseRunningApp(const Who: String): Boolean;
var
  Wnd: HWND;
  I: Integer;
begin
  Result := True;
  if not AppRunning then
    Exit;
  Log('GBAdhoc XMB is running');
  if SuppressibleMsgBox('GBAdhoc XMB is running.' + #13#10#13#10 +
       Who + ' closes it first. A USB link or an online room it hosts ends now; an entry ' +
       'being written is finished or undone the next time the PSP is connected.' + #13#10#13#10 +
       'Close GBAdhoc XMB?', mbConfirmation, MB_OKCANCEL, IDOK) <> IDOK then
  begin
    Result := False;
    Exit;
  end;
  for I := 1 to 100 do
  begin
    Wnd := FindWindowByClassName(APP_CLASS);
    if Wnd <> 0 then
      PostMessage(Wnd, WM_APP_QUIT, 0, 0);
    Sleep(200);
    if not AppRunning then
    begin
      Log('GBAdhoc XMB closed');
      Exit;
    end;
  end;
  Result := not AppRunning;
end;

{ the value of "key":"..." in the driver step's result JSON (enough for its messages) }
function JsonStr(const Json, Key: String): String;
var
  P: Integer;
  S: String;
begin
  Result := '';
  P := Pos('"' + Key + '":"', Json);
  if P = 0 then
    Exit;
  S := Copy(Json, P + Length(Key) + 4, MaxInt);
  P := Pos('"', S);
  if P > 0 then
    Result := Copy(S, 1, P - 1);
end;

function ReadText(const Path: String): String;
var
  A: AnsiString;
begin
  Result := '';
  if LoadStringFromFile(Path, A) then
    Result := String(A);
end;

{ GBAdhoc-XMB.exe --usb-driver ... (desktop/usbdrv.c), hidden, waited for.
  Returns its exit code (0 = done), or -1 when it could not be started; Json: its result. }
function RunDriverStep(const Exe, Args, ResultPath: String; var Json: String): Integer;
var
  Code: Integer;
begin
  DeleteFile(ResultPath);
  Log('driver step: ' + Exe + ' ' + Args);
  if not Exec(Exe, Args + ' --result "' + ResultPath + '"', '', SW_HIDE, ewWaitUntilTerminated, Code) then
  begin
    Log('driver step: could not start (' + SysErrorMessage(Code) + ')');
    Json := '';
    Result := -1;
    Exit;
  end;
  Json := ReadText(ResultPath);
  Log('driver step: exit ' + IntToStr(Code) + ', result ' + Json);
  Result := Code;
end;

procedure InstallDriver;
var
  Json, Err: String;
  Code: Integer;
begin
  WizardForm.StatusLabel.Caption := 'Installing the USB driver for GBAdhoc Link (this can take a minute)...';
  Code := RunDriverStep(ExpandConstant('{app}\{#AppExe}'),
                        '--usb-driver install --if-missing --dir "' + ExpandConstant('{tmp}\usbdrv') + '"',
                        ExpandConstant('{tmp}\usbdrv-result.json'), Json);
  if Code <> 0 then
  begin
    Err := JsonStr(Json, 'error');
    if Err = '' then
      Err := 'The driver step ended with code ' + IntToStr(Code) + '.';
    SuppressibleMsgBox('The USB driver for GBAdhoc Link was not installed:' + #13#10#13#10 + Err + #13#10#13#10 +
      'GBAdhoc XMB is installed and works without it. Only playing online over USB needs the driver: ' +
      'the Online tab''s Install driver button tries again.', mbInformation, MB_OK, IDOK);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not CloseRunningApp('Setup') then
    Result := 'GBAdhoc XMB is still running. Quit it (from its icon in the notification area if ' +
              'its window is closed), then run Setup again.';
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('usbdriver') then
    InstallDriver;
end;

function InitializeUninstall: Boolean;
begin
  Result := CloseRunningApp('Uninstall');
  if not Result then
    SuppressibleMsgBox('GBAdhoc XMB is still running. Quit it (from its icon in the notification area ' +
      'if its window is closed), then uninstall again.', mbError, MB_OK, IDOK);
end;

{ before the files go: the driver (with the app's own driver step), and the question about
  the app's folder (removed after the files) }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Exe, Tmp, Json, Err: String;
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    Exe := ExpandConstant('{app}\{#AppExe}');
    Tmp := AddBackslash(GetTempDir) + 'GBAdhocXMB-uninstall-result.json';
    if FileExists(Exe) then
    begin
      { what is there (read only), then ask only if there is something to remove }
      RunDriverStep(Exe, '--usb-driver uninstall --only-ours --dry-run', Tmp, Json);
      if Pos('Would remove', Json) > 0 then
        if SuppressibleMsgBox('Also remove the USB driver GBAdhoc XMB installed for GBAdhoc Link?' + #13#10#13#10 +
             'This removes the WinUSB driver package for the PSP in USB (via PC) mode (USB ID 054C:01CF) ' +
             'and the certificate made for it. Other devices and drivers are not touched. Keep it if ' +
             'you still use the portable GBAdhoc XMB or GBAdhoc Link.', mbConfirmation, MB_YESNO, IDYES) = IDYES then
        begin
          Code := RunDriverStep(Exe, '--usb-driver uninstall --only-ours', Tmp, Json);
          if Code <> 0 then
          begin
            Err := JsonStr(Json, 'error');
            if Err = '' then
              Err := 'The driver step ended with code ' + IntToStr(Code) + '.';
            SuppressibleMsgBox('The USB driver was not fully removed: ' + Err + #13#10#13#10 +
              'Device Manager or Zadig can remove it.', mbInformation, MB_OK, IDOK);
          end;
        end;
      DeleteFile(Tmp);
    end;
    RemoveData := DirExists(ExpandConstant('{localappdata}\GBAdhoc XMB')) and
      (SuppressibleMsgBox('Also remove your GBAdhoc XMB settings and downloads on this PC?' + #13#10#13#10 +
         ExpandConstant('{localappdata}\GBAdhoc XMB') + ' (settings, the art and list cache, the log, ' +
         'the driver''s work folders).' + #13#10#13#10 +
         'The entries on your PSP, your ROMs and your saves are not touched either way.',
         mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES);
  end;
  if (CurUninstallStep = usPostUninstall) and RemoveData then
  begin
    if DelTree(ExpandConstant('{localappdata}\GBAdhoc XMB'), True, True, True) then
      Log('removed the app folder')
    else
      Log('could not remove all of the app folder');
  end;
end;
