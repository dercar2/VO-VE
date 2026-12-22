#ifndef SourceDir
  #error SourceDir is required
#endif
#ifndef OutputDir
  #error OutputDir is required
#endif
#ifndef AppVersion
  #error AppVersion is required
#endif

#define AppName "VO-VE"
#define AppExeName "vove-ui-qt.exe"

[Setup]
#ifdef InstallerTestIdentity
AppId={{A3DFA875-1E66-4DBD-93C5-488F437F61C1}
#else
AppId={{F2C1B6D9-E1A6-4D94-A27C-CE24F7AE58B0}
#endif
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=VO-VE contributors
VersionInfoVersion={#AppVersion}.0
VersionInfoDescription=VO-VE installer
DefaultDirName={autopf}\VO-VE
DefaultGroupName=VO-VE
DisableWelcomePage=yes
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
AllowNoIcons=yes
OutputDir={#OutputDir}
OutputBaseFilename=VO-VE-{#AppVersion}-windows-x64-setup
SetupIconFile={#SourcePath}\vo-ve.ico
SetupArchitecture=x64
PrivilegesRequired=lowest
WizardStyle=modern
ShowLanguageDialog=no
Compression=lzma2/ultra64
SolidCompression=yes
UninstallDisplayIcon={app}\vo-ve.ico
LicenseFile={#SourceDir}\LICENSE
ChangesAssociations=no
ChangesEnvironment=no
CloseApplications=force
RestartApplications=no
RestartIfNeededByRun=no
TerminalServicesAware=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[CustomMessages]
english.RuntimeAccessFailed=Could not prepare the preview handlers. Setup code: %1. Please send the installation log to support.
russian.RuntimeAccessFailed=Не удалось подготовить обработчики просмотра. Код установки: %1. Передайте журнал установки разработчикам.
english.InstallerStartMenu=Create a Start menu shortcut
russian.InstallerStartMenu=Создать пункт меню в панели Пуск
; The panel can switch independently of the native wizard language.
ComponentInstalled_en=detected
ComponentMissing_en=not found
ComponentDownload_en=Download
ComponentOpenFailed_en=The official page could not be opened:
ComponentInstalled_ru=есть
ComponentMissing_ru=отсутствует
ComponentDownload_ru=Скачать
ComponentOpenFailed_ru=Не удалось открыть официальную страницу:
InstallerTitle_en=Setup - {#AppName} {#AppVersion}
InstallerDesktop_en=Create a Desktop shortcut
InstallerStartMenu_en=Create a Start menu shortcut
InstallerAccept_en=I accept
InstallerDecline_en=I do not accept
InstallerInstall_en=Install
InstallerRussian_en=Russian
InstallerEnglish_en=English
InstallerRestartFailed_en=Setup could not restart in the selected language:
InstallerTitle_ru=Установка — {#AppName} {#AppVersion}
InstallerDesktop_ru=Создать значок на Рабочем столе
InstallerStartMenu_ru=Создать пункт меню в панели Пуск
InstallerAccept_ru=Принимаю
InstallerDecline_ru=Не принимаю
InstallerInstall_ru=Установить
InstallerRussian_ru=Русский
InstallerEnglish_ru=Английский
InstallerRestartFailed_ru=Не удалось перезапустить установщик на выбранном языке:
Package_ru=Основной пакет
Package_en=Main package
Tagline_ru=VO-VE - ультралёгкий просмотрщик графики
Tagline_en=VO-VE - an ultra-lightweight graphics viewer
Extras_ru=Дополнения
Extras_en=Additions
Required_ru=Обязательные
Required_en=Required
RequiredNote_ru=Без этих дополнений работоспособность VO-VE будет ограничена
RequiredNote_en=Without these additions some VO-VE formats will be unavailable
GhostNote_ru=Требуется для отображения PS, EPS и классических PostScript AI
GhostNote_en=Required for PS, EPS and classic PostScript AI files
Recommended_ru=Горячо рекомендуемые:
Recommended_en=Highly recommended:
RecommendedNote_ru=С этими дополнениями вы сможете насладиться работой VO-VE в полной мере
RecommendedNote_en=These additions provide the complete VO-VE experience
FontTitle_ru=шрифт LINE Seed JP
FontTitle_en=LINE Seed JP font
FontNote_ru=Обеспечивает отличный внешний вид интерфейса (как в этом окне), без него выглядит хуже
FontNote_en=Provides the intended interface appearance (as in this window)
SearchNote_ru=Обеспечивает мгновенный глобальный поиск макетов в любых уголках системного диска и на сетевых локальных дисках
SearchNote_en=Provides instant global search across local system and indexed network drives
DownloadNote_ru=Скачанные дополнения устанавливаются отдельно от VO-VE
DownloadNote_en=Downloaded additions must be installed separately from VO-VE
Agreement_ru=Лицензионное соглашение
Agreement_en=License agreement

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: checkedonce
Name: "startmenuicon"; Description: "{cm:InstallerStartMenu}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: checkedonce

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourcePath}\vo-ve.ico"; DestDir: "{app}"; Flags: ignoreversion
; A separate stream lets the front page open without decompressing the runtime.
Source: "{#SourcePath}\artwork\installer-regular.ttf"; DestDir: "{tmp}"; Flags: dontcopy solidbreak
Source: "{#SourcePath}\artwork\installer-bold.ttf"; DestDir: "{tmp}"; Flags: dontcopy
Source: "{#SourcePath}\artwork\installer-OFL.txt"; DestDir: "{tmp}"; Flags: dontcopy
Source: "{#SourcePath}\artwork\installer-background.png"; DestDir: "{tmp}"; Flags: dontcopy
Source: "{#SourcePath}\artwork\installer-toggle-on.png"; DestDir: "{tmp}"; Flags: dontcopy
Source: "{#SourcePath}\artwork\installer-toggle-off.png"; DestDir: "{tmp}"; Flags: dontcopy
Source: "{#SourcePath}\artwork\installer-action.png"; DestDir: "{tmp}"; Flags: dontcopy
Source: "{#SourcePath}\artwork\installer-action-disabled.png"; DestDir: "{tmp}"; Flags: dontcopy

#ifdef InstallerTestIdentity
; Never create or remove the user's real shortcuts from the component matrix.
[Icons]
Name: "{app}\test-start"; Filename: "{app}\{#AppExeName}"; Check: ShouldCreateStartMenuShortcut
Name: "{app}\test-desktop"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon
#else
[Icons]
Name: "{group}\VO-VE"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; IconFilename: "{code:ShellIconFile}"; Check: ShouldCreateStartMenuShortcut
Name: "{autodesktop}\VO-VE"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; IconFilename: "{code:ShellIconFile}"; Tasks: desktopicon

[InstallDelete]
Type: files; Name: "{group}\VO-VE.lnk"; Check: RemoveStartMenuShortcut
Type: files; Name: "{autodesktop}\VO-VE.lnk"; Check: RemoveDesktopShortcut
#endif

#ifndef InstallerTestIdentity
[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,VO-VE}"; Flags: nowait postinstall skipifsilent
#endif

[UninstallRun]
Filename: "{app}\vove-preview-helper.exe"; Parameters: "--request-installation-shutdown"; RunOnceId: "VO-VE preview helper shutdown"; Flags: runhidden waituntilterminated

[Code]
function ShellIconFile(Param: String): String;
var
  LightTheme: Cardinal;
begin
  LightTheme := 0;
  RegQueryDWordValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Themes\Personalize',
    'SystemUsesLightTheme', LightTheme);
  if LightTheme = 0 then Result := ExpandConstant('{app}\vo-ve-light.ico')
  else Result := ExpandConstant('{app}\vo-ve-dark.ico');
end;

function RemoveDesktopShortcut: Boolean;
begin
  { A silent update has no interactive task selection. Preserve the user's
    existing shortcut unless an interactive install explicitly clears it. }
  Result := (not WizardSilent) and (not WizardIsTaskSelected('desktopicon'));
end;

function RemoveStartMenuShortcut: Boolean;
begin
  Result := (not WizardSilent) and (not WizardIsTaskSelected('startmenuicon'));
end;

procedure LogRuntimePreparation(const S: String; const Error, FirstLine: Boolean);
begin
  Log('VO-VE runtime preparation: ' + Copy(S, 1, 512));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Helper: String;
  ResultCode: Integer;
begin
  Result := '';
  Helper := ExpandConstant('{app}\vove-preview-helper.exe');
  if FileExists(Helper) then
  begin
    if Exec(Helper, '--request-installation-shutdown', '', SW_HIDE,
            ewWaitUntilTerminated, ResultCode) then
      Log(Format('VO-VE existing preview helper shutdown returned %d.', [ResultCode]))
    else
      Log('VO-VE existing preview helper shutdown could not be started; Restart Manager remains available.');
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
begin
  if CurStep = ssPostInstall then
  begin
    ResultCode := -1;
    if not ExecAndLogOutput(ExpandConstant('{app}\vove-preview-helper.exe'), '--prepare-worker-runtime',
      ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ResultCode,
      @LogRuntimePreparation) or (ResultCode <> 0) then
      RaiseException(FmtMessage(CustomMessage('RuntimeAccessFailed'), [IntToStr(ResultCode)]));
    Log('Prepared read/execute access for the VO-VE decoder profile.');
  end;
end;

const
  InstallerDesignWidth = 540;
  InstallerDesignHeight = 860;
  PanelFontFlags = $30; { FR_PRIVATE or FR_NOT_ENUM }
  PanelInk = $00403821;
  PanelMuted = $006F6F6F;
  PanelCyan = $00B6A55E;
  PanelOrange = $000079FF;
  PanelGreen = $0072BB5D;
  PanelRed = $007474FF;
  PanelPaper = $00BBE4F1;
  StartMenuShortcutPolicyVersion = '1';
  LineSeedUrl = 'https://raw.githubusercontent.com/google/fonts/main/ofl/lineseedjp/LINESeedJP-Regular.ttf';
  GhostscriptUrl = 'https://ghostscript.com/releases/gsdnld.html';
  EverythingUrl = 'https://www.voidtools.com/downloads/';

function PostButtonClick(Window: HWND; Msg: LongWord; WParam, LParam: NativeInt): Boolean;
  external 'PostMessageW@user32.dll stdcall';
function SetProcessVariable(Name, Value: String): Boolean;
  external 'SetEnvironmentVariableW@kernel32.dll stdcall';
function FindWindow(ClassName, WindowName: String): HWND;
  external 'FindWindowW@user32.dll stdcall';
function GetDriveType(RootPathName: String): LongWord;
  external 'GetDriveTypeW@kernel32.dll stdcall';
function GetSystemMetrics(Index: Integer): Integer;
  external 'GetSystemMetrics@user32.dll stdcall';
function SystemParametersInfo(Action, Param: LongWord; var Data: TRect;
  Update: LongWord): Boolean;
  external 'SystemParametersInfoW@user32.dll stdcall';
function WindowsSendMessage(Window: HWND; Msg: LongWord; WParam: LongInt;
  LParam: LongInt): LongInt;
  external 'SendMessageW@user32.dll stdcall';
function AddFontResourceEx(Path: String; Flags: Cardinal; Reserved: NativeInt): Integer;
  external 'AddFontResourceExW@gdi32.dll stdcall';
function RemoveFontResourceEx(Path: String; Flags: Cardinal; Reserved: NativeInt): Boolean;
  external 'RemoveFontResourceExW@gdi32.dll stdcall';
#ifdef InstallerTestIdentity
function GetFontData(DC: NativeUInt; Table, Offset: Cardinal; Buffer: NativeInt; Count: Cardinal): Cardinal;
  external 'GetFontData@gdi32.dll stdcall';
#endif

var
  InstallerPage: TWizardPage;
  InstallerPanel: TPanel;
  RussianBackground, EnglishBackground: TBitmapImage;
  RegularFontPath, BoldFontPath, PanelFamily: String;
  Artwork: TStringList;
  PanelLanguage: String;
  DesktopRow, StartMenuRow, LineSeedRow, GhostscriptRow, EverythingRow: TBitmapImage;
  EverythingTail, AcceptRow, DeclineRow: TBitmapImage;
  DesktopToggle: TBitmapButton;
  StartMenuToggle: TBitmapButton;
  LineSeedToggle: TBitmapButton;
  GhostscriptToggle: TBitmapButton;
  EverythingToggle: TBitmapButton;
  LineSeedStatus: TBitmapButton;
  GhostscriptStatus: TBitmapButton;
  EverythingStatus: TBitmapButton;
  DownloadButton: TBitmapButton;
  AcceptToggle: TBitmapButton;
  DeclineToggle: TBitmapButton;
  InstallButton: TBitmapButton;
  RussianTarget: TBitmapButton;
  EnglishTarget: TBitmapButton;
  InstallerLicense: TNewMemo;
  OriginalWizardWidth: Integer;
  OriginalWizardHeight: Integer;
  OriginalCancelTabStop: Boolean;
  InstallerCustomMode: Boolean;
  InstallingInSelectedLanguage, ResumeInstall: Boolean;
  RecheckOnReturn: Boolean;
  LicenseAccepted: Boolean;
  DesktopSelected: Boolean;
  StartMenuSelected: Boolean;
  LineSeedSelected: Boolean;
  GhostscriptSelected: Boolean;
  EverythingSelected: Boolean;
  LineSeedInstalled: Boolean;
  GhostscriptInstalled: Boolean;
  EverythingInstalled: Boolean;
  StartMenuShortcutMigrationNeeded: Boolean;
  StartMenuSelectionTouched: Boolean;

function ShouldCreateStartMenuShortcut: Boolean;
begin
  Result := WizardIsTaskSelected('startmenuicon') or
    (StartMenuShortcutMigrationNeeded and (not StartMenuSelectionTouched) and
     (ExpandConstant('{param:VOVESTARTMENU|}') <> '0'));
end;

#ifdef InstallerTestIdentity
function ForcedComponentState(const VariableName: String; var Forced: Boolean): Boolean;
var
  Value: String;
begin
  Value := Lowercase(GetEnv(VariableName));
  Result := (Value = 'installed') or (Value = 'missing');
  if Result then
    Forced := Value = 'installed';
end;
#endif

function FileExistsInProgramFiles(const RelativePath: String): Boolean;
begin
  Result := FileExists(ExpandConstant('{commonpf64}\' + RelativePath)) or
    FileExists(ExpandConstant('{commonpf32}\' + RelativePath));
end;

function IsLocalFixedPath(const Path: String): Boolean;
var
  Drive: String;
begin
  Result := False;
  if (Length(Path) >= 2) and (Copy(Path, 1, 2) = '\\') then
    Exit;
  Drive := ExtractFileDrive(Path);
  Result := (Length(Drive) = 2) and (Drive[2] = ':') and
    (GetDriveType(AddBackslash(Drive)) = 3);
end;

function VersionedBinaryIsPlausible(const Path: String; var Major: Integer): Boolean;
var
  Version: String;
  Separator: Integer;
  Minor: Integer;
begin
  Major := -1;
  Result := IsLocalFixedPath(Path) and FileExists(Path) and
    GetVersionNumbersString(Path, Version);
  if Result then
  begin
    Separator := Pos('.', Version);
    Result := Separator > 1;
    if Result then
    begin
      Major := StrToIntDef(Copy(Version, 1, Separator - 1), -1);
      Delete(Version, 1, Separator);
      Separator := Pos('.', Version);
      if Separator = 0 then
        Separator := Length(Version) + 1;
      Minor := StrToIntDef(Copy(Version, 1, Separator - 1), -1);
      Result := (Major > 0) and (Minor >= 0);
    end;
  end;
end;

function GhostscriptExecutableIsValid(const ExecutablePath: String): Boolean;
var
  ExecutableName: String;
  DllPath: String;
  ExecutableMajor: Integer;
  DllMajor: Integer;
begin
  Result := False;
  if not IsLocalFixedPath(ExecutablePath) then
    Exit;

  if not VersionedBinaryIsPlausible(ExecutablePath, ExecutableMajor) then
    Exit;
  ExecutableName := Lowercase(ExtractFileName(ExecutablePath));
  if ExecutableName = 'gswin64c.exe' then
    DllPath := AddBackslash(ExtractFileDir(ExecutablePath)) + 'gsdll64.dll'
  else if ExecutableName = 'gswin32c.exe' then
    DllPath := AddBackslash(ExtractFileDir(ExecutablePath)) + 'gsdll32.dll'
  else if ExecutableName = 'gs.exe' then
  begin
    DllPath := AddBackslash(ExtractFileDir(ExecutablePath)) + 'gsdll64.dll';
    if VersionedBinaryIsPlausible(DllPath, DllMajor) and
      (ExecutableMajor = DllMajor) then
    begin
      Result := True;
      Exit;
    end;
    DllPath := AddBackslash(ExtractFileDir(ExecutablePath)) + 'gsdll32.dll';
  end
  else
    Exit;

  Result := VersionedBinaryIsPlausible(DllPath, DllMajor) and
    (ExecutableMajor = DllMajor);
end;

function DirectoryContainsGhostscript(const Root: String): Boolean;
var
  FindRec: TFindRec;
  DirectoryPath: String;
begin
  Result := False;
  if not DirExists(Root) then
    Exit;

  if FindFirst(AddBackslash(Root) + 'gs*', FindRec) then
  begin
    try
      repeat
        DirectoryPath := AddBackslash(Root) + FindRec.Name;
        if DirExists(DirectoryPath) and
          (GhostscriptExecutableIsValid(AddBackslash(DirectoryPath) + 'bin\gswin64c.exe') or
           GhostscriptExecutableIsValid(AddBackslash(DirectoryPath) + 'bin\gswin32c.exe')) then
        begin
          Result := True;
          Exit;
        end;
      until not FindNext(FindRec);
    finally
      FindClose(FindRec);
    end;
  end;
end;

function RegistryContainsGhostscript(const RootKey: Integer; const RootPath: String): Boolean;
var
  Versions: TArrayOfString;
  DllPath: String;
  BinPath: String;
  Index: Integer;
begin
  Result := False;
  if not RegGetSubkeyNames(RootKey, RootPath, Versions) then
    Exit;

  for Index := 0 to GetArrayLength(Versions) - 1 do
  begin
    if RegQueryStringValue(RootKey, RootPath + '\' + Versions[Index], 'GS_DLL', DllPath) then
    begin
      BinPath := AddBackslash(ExtractFileDir(DllPath));
      if GhostscriptExecutableIsValid(BinPath + 'gswin64c.exe') or
        GhostscriptExecutableIsValid(BinPath + 'gswin32c.exe') then
      begin
        Result := True;
        Exit;
      end;
    end;
  end;
end;

function GhostscriptExecutableOnPath: Boolean;
var
  Remaining: String;
  DirectoryPath: String;
  Separator: Integer;
begin
  Result := False;
  Remaining := GetEnv('PATH');
  while Remaining <> '' do
  begin
    Separator := Pos(';', Remaining);
    if Separator = 0 then
    begin
      DirectoryPath := Remaining;
      Remaining := '';
    end
    else
    begin
      DirectoryPath := Copy(Remaining, 1, Separator - 1);
      Delete(Remaining, 1, Separator);
    end;
    DirectoryPath := RemoveQuotes(Trim(DirectoryPath));
    if (DirectoryPath <> '') and IsLocalFixedPath(DirectoryPath) and
      (GhostscriptExecutableIsValid(AddBackslash(DirectoryPath) + 'gswin64c.exe') or
       GhostscriptExecutableIsValid(AddBackslash(DirectoryPath) + 'gswin32c.exe') or
       GhostscriptExecutableIsValid(AddBackslash(DirectoryPath) + 'gs.exe')) then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

function RegistryContainsLineSeed(const RootKey: Integer): Boolean;
var
  ValueNames: TArrayOfString;
  FontPath: String;
  CandidatePath: String;
  Index: Integer;
begin
  Result := False;
  if not RegGetValueNames(RootKey, 'SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts',
    ValueNames) then
    Exit;

  for Index := 0 to GetArrayLength(ValueNames) - 1 do
  begin
    if Pos('LINE SEED JP', Uppercase(ValueNames[Index])) = 1 then
    begin
      if RegQueryStringValue(RootKey, 'SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts',
        ValueNames[Index], FontPath) then
      begin
        CandidatePath := FontPath;
        if ExtractFileDrive(CandidatePath) = '' then
          CandidatePath := AddBackslash(ExpandConstant('{fonts}')) + CandidatePath;
        if IsLocalFixedPath(CandidatePath) and FileExists(CandidatePath) then
        begin
          Result := True;
          Exit;
        end;
      end;
    end;
  end;
end;

function DetectLineSeed: Boolean;
#ifdef InstallerTestIdentity
var
  Forced: Boolean;
#endif
begin
#ifdef InstallerTestIdentity
  if ForcedComponentState('VOVE_INSTALLER_TEST_LINE_SEED', Forced) then
  begin
    Result := Forced;
    Exit;
  end;
#endif
  Result := RegistryContainsLineSeed(HKLM64) or RegistryContainsLineSeed(HKLM32) or
    RegistryContainsLineSeed(HKCU);
end;

function DetectGhostscript: Boolean;
#ifdef InstallerTestIdentity
var
  Forced: Boolean;
#endif
begin
#ifdef InstallerTestIdentity
  if GetEnv('VOVE_INSTALLER_TEST_GHOSTSCRIPT_PATH_ONLY') = '1' then
  begin
    Result := GhostscriptExecutableOnPath;
    Exit;
  end;
  if ForcedComponentState('VOVE_INSTALLER_TEST_GHOSTSCRIPT', Forced) then
  begin
    Result := Forced;
    Exit;
  end;
#endif
  Result := GhostscriptExecutableOnPath or
    DirectoryContainsGhostscript(ExpandConstant('{commonpf64}\gs')) or
    DirectoryContainsGhostscript(ExpandConstant('{commonpf32}\gs')) or
    RegistryContainsGhostscript(HKLM64, 'SOFTWARE\GPL Ghostscript') or
    RegistryContainsGhostscript(HKLM64, 'SOFTWARE\Artifex Ghostscript') or
    RegistryContainsGhostscript(HKLM32, 'SOFTWARE\GPL Ghostscript') or
    RegistryContainsGhostscript(HKLM32, 'SOFTWARE\Artifex Ghostscript');
end;

function RegisteredEverythingExists(const RootKey: Integer): Boolean;
var
  RegisteredPath: String;
begin
  Result := RegQueryStringValue(RootKey,
    'SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\Everything.exe', '', RegisteredPath) and
    IsLocalFixedPath(RemoveQuotes(RegisteredPath)) and
    FileExists(RemoveQuotes(RegisteredPath));
end;

function DirectoryContainsEverything(const Root: String): Boolean;
var
  FindRec: TFindRec;
  DirectoryPath: String;
begin
  Result := False;
  if not DirExists(Root) then
    Exit;

  if FindFirst(AddBackslash(Root) + 'Everything*', FindRec) then
  begin
    try
      repeat
        DirectoryPath := AddBackslash(Root) + FindRec.Name;
        if DirExists(DirectoryPath) and
          (FileExists(AddBackslash(DirectoryPath) + 'Everything.exe') or
           FileExists(AddBackslash(DirectoryPath) + 'Everything64.exe')) then
        begin
          Result := True;
          Exit;
        end;
      until not FindNext(FindRec);
    finally
      FindClose(FindRec);
    end;
  end;
end;

function ExecutableOnLocalFixedPath(const ExecutableName: String): Boolean;
var
  Remaining: String;
  DirectoryPath: String;
  Separator: Integer;
begin
  Result := False;
  Remaining := GetEnv('PATH');
  while Remaining <> '' do
  begin
    Separator := Pos(';', Remaining);
    if Separator = 0 then
    begin
      DirectoryPath := Remaining;
      Remaining := '';
    end
    else
    begin
      DirectoryPath := Copy(Remaining, 1, Separator - 1);
      Delete(Remaining, 1, Separator);
    end;
    DirectoryPath := RemoveQuotes(Trim(DirectoryPath));
    if (DirectoryPath <> '') and IsLocalFixedPath(DirectoryPath) and
      FileExists(AddBackslash(DirectoryPath) + ExecutableName) then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

function EverythingIpcAvailable: Boolean;
begin
  Result := FindWindow('EVERYTHING_TASKBAR_NOTIFICATION', '') <> 0;
end;

function DetectEverything: Boolean;
#ifdef InstallerTestIdentity
var
  Forced: Boolean;
#endif
begin
#ifdef InstallerTestIdentity
  if GetEnv('VOVE_INSTALLER_TEST_EVERYTHING_PATH_ONLY') = '1' then
  begin
    Result := ExecutableOnLocalFixedPath('Everything.exe') or
      ExecutableOnLocalFixedPath('Everything64.exe');
    Exit;
  end;
  if ForcedComponentState('VOVE_INSTALLER_TEST_EVERYTHING', Forced) then
  begin
    Result := Forced;
    Exit;
  end;
#endif
  Result := EverythingIpcAvailable or ExecutableOnLocalFixedPath('Everything.exe') or
    ExecutableOnLocalFixedPath('Everything64.exe') or
    FileExistsInProgramFiles('Everything\Everything.exe') or
    FileExistsInProgramFiles('Everything\Everything64.exe') or
    DirectoryContainsEverything(ExpandConstant('{commonpf64}')) or
    DirectoryContainsEverything(ExpandConstant('{commonpf32}')) or
    FileExists(ExpandConstant('{localappdata}\Everything\Everything.exe')) or
    FileExists(ExpandConstant('{localappdata}\Everything\Everything64.exe')) or
    RegisteredEverythingExists(HKLM64) or RegisteredEverythingExists(HKLM32) or
    RegisteredEverythingExists(HKCU);
end;

function PanelSuffix: String;
begin
  if PanelLanguage = 'russian' then
    Result := 'ru'
  else
    Result := 'en';
end;

function PanelText(const Name: String): String;
begin
  Result := CustomMessage(Name + '_' + PanelSuffix);
end;

{ Only the custom page uses these faces. Never install a Windows font or affect detection. }
function LoadPanelFont(const Name: String): String;
begin
#ifdef InstallerTestIdentity
  if (Name = 'bold') and (GetEnv('VOVE_INSTALLER_TEST_FONT_FALLBACK') = '1') then
  begin
    Result := '';
    Exit;
  end;
#endif
  Result := ExpandConstant('{tmp}\installer-' + Name + '.ttf');
  if AddFontResourceEx(Result, PanelFontFlags, 0) = 0 then Result := '';
end;

#ifdef InstallerTestIdentity
procedure VerifyPanelFont(Canvas: TCanvas; const Path: String);
var
  Bytes: Int64;
begin
  if GetEnv('VOVE_INSTALLER_TEST_FONT_FALLBACK') = '1' then
  begin
    if PanelFamily <> 'Segoe UI' then RaiseException('Missing face did not trigger fallback');
    Exit;
  end;
  { Check the selected GDI face, not just the requested family name. }
  if (Path = '') or not FileSize64(Path, Bytes) or
    (GetFontData(Canvas.Handle, 0, 0, 0, 0) <> Bytes) then
    RaiseException('Setup did not select the expected private font');
end;
#endif

procedure PrepareBitmap(Bitmap: TBitmap; Width, Height: Integer; const Base: String);
var
  Image: TPngImage;
  Bounds: TRect;
begin
  if Base = '' then
  begin
    Bitmap.Width := Width * 2;
    Bitmap.Height := Height * 2;
    Bounds.Left := 0;
    Bounds.Top := 0;
    Bounds.Right := Bitmap.Width;
    Bounds.Bottom := Bitmap.Height;
    Bitmap.Canvas.Brush.Color := PanelPaper;
    Bitmap.Canvas.FillRect(Bounds);
  end
  else
  begin
    Image := TPngImage.Create;
    try
      Image.LoadFromFile(ExpandConstant('{tmp}\installer-' + Base + '.png'));
      Bitmap.Assign(Image);
    finally
      Image.Free;
    end;
  end;
  Bitmap.Canvas.Brush.Style := bsClear;
  Bitmap.Canvas.Font.Name := PanelFamily;
end;

{ Draw once at twice the design resolution, using the same coordinates as Install.ai. }
procedure PanelLine(Canvas: TCanvas; X, Y, Size, Color: Integer; const Value: String);
begin
  if Size >= 20 then Canvas.Font.Style := [fsBold] else Canvas.Font.Style := [];
  Canvas.Font.Height := -2 * Size;
  Canvas.Font.Color := Color;
  Canvas.TextOut(2 * X, 2 * Y - 2, Value);
end;

procedure PanelNote(Canvas: TCanvas; Y, Width: Integer; Value: String);
var
  BreakAt: Integer;
begin
  Canvas.Font.Style := [];
  Canvas.Font.Height := -22;
  while Value <> '' do
  begin
    BreakAt := Length(Value);
    while (BreakAt > 0) and (Canvas.TextWidth(Copy(Value, 1, BreakAt)) > 2 * Width) do
    begin
      while (BreakAt > 0) and (Value[BreakAt] <> ' ') do Dec(BreakAt);
      Dec(BreakAt);
    end;
    if BreakAt <= 0 then BreakAt := Length(Value);
    PanelLine(Canvas, 68, Y, 11, PanelMuted, Copy(Value, 1, BreakAt));
    Delete(Value, 1, BreakAt + 1);
    Y := Y + 13;
  end;
end;

function OptionLabel(const Name: String): String;
begin
  Result := PanelText(Name);
  Result := AnsiLowercase(Copy(Result, 1, 1)) + Copy(Result, 2, Length(Result));
end;

procedure PaintPanel(Bitmap: TBitmap);
var
  C: TCanvas;
  RuColor, EnColor: Integer;
begin
  C := Bitmap.Canvas;
  C.Brush.Style := bsClear;
  C.Font.Name := PanelFamily;
  RuColor := PanelInk;
  EnColor := PanelInk;
  if PanelLanguage = 'russian' then RuColor := PanelOrange else EnColor := PanelOrange;
  PanelLine(C, 36, 14, 15, PanelCyan, '{#AppVersion}');
  PanelLine(C, 455, 14, 14, RuColor, 'RU');
  PanelLine(C, 479, 14, 14, PanelInk, '|');
  PanelLine(C, 491, 14, 14, EnColor, 'EN');
  PanelLine(C, 36, 146, 22, PanelInk, PanelText('Package'));
#ifdef InstallerTestIdentity
  VerifyPanelFont(C, BoldFontPath);
#endif
  PanelLine(C, 36, 173, 14, PanelInk, PanelText('Tagline'));
#ifdef InstallerTestIdentity
  VerifyPanelFont(C, RegularFontPath);
#endif
  PanelLine(C, 68, 207, 14, PanelInk, OptionLabel('InstallerDesktop'));
  PanelLine(C, 68, 242, 14, PanelInk, OptionLabel('InstallerStartMenu'));
  PanelLine(C, 36, 286, 22, PanelInk, PanelText('Extras'));
  PanelLine(C, 36, 313, 15, PanelOrange, PanelText('Required'));
  PanelLine(C, 36, 335, 11, PanelMuted, PanelText('RequiredNote'));
  PanelLine(C, 68, 362, 14, PanelInk, 'Ghostscript');
  PanelLine(C, 68, 386, 11, PanelMuted, PanelText('GhostNote'));
  PanelLine(C, 36, 418, 15, PanelCyan, PanelText('Recommended'));
  PanelLine(C, 36, 440, 11, PanelMuted, PanelText('RecommendedNote'));
  PanelLine(C, 68, 468, 14, PanelInk, PanelText('FontTitle'));
  PanelNote(C, 492, 410, PanelText('FontNote'));
  PanelLine(C, 68, 528, 14, PanelInk, 'Everything');
  PanelNote(C, 552, 330, PanelText('SearchNote'));
  PanelLine(C, 82, 624, 11, PanelOrange, 'N.B.');
  PanelLine(C, 111, 624, 10, PanelMuted, PanelText('DownloadNote'));
  PanelLine(C, 36, 657, 21, PanelInk, PanelText('Agreement'));
  PanelLine(C, 68, 786, 13, PanelGreen, PanelText('InstallerAccept'));
  PanelLine(C, 68, 818, 13, PanelRed, PanelText('InstallerDecline'));
end;

procedure PaintButton(Bitmap: TBitmap; const Name, Caption: String);
var
  Color: Integer;
  C: TCanvas;
begin
  if Pos('toggle-', Name) = 1 then
    PrepareBitmap(Bitmap, 32, 32, Name)
  else if Pos('status-', Name) = 1 then
  begin
    PrepareBitmap(Bitmap, 110, 22, '');
    if Pos('status-present-', Name) = 1 then Color := PanelGreen else Color := PanelRed;
    PanelLine(Bitmap.Canvas, 0, 0, 12, Color, Caption);
  end
  else
  begin
    if Pos('-disabled-', Name) <> 0 then
    begin
      PrepareBitmap(Bitmap, 92, 30, 'action-disabled');
      Color := PanelPaper;
    end
    else
    begin
      PrepareBitmap(Bitmap, 92, 30, 'action');
      Color := clWhite;
    end;
    C := Bitmap.Canvas;
    C.Font.Height := -26;
    C.Font.Color := Color;
    C.TextOut((Bitmap.Width - C.TextWidth(Caption)) div 2,
      (Bitmap.Height - C.TextHeight(Caption)) div 2 - 2, Caption);
  end;
end;

procedure SetButtonArtwork(Button: TBitmapButton; const Name: String);
var
  Index: Integer;
  Image: TBitmapImage;
begin
  Index := Artwork.IndexOf(Name);
  if Index < 0 then
  begin
    { The page owns the decoded images; the list is just an index. }
    Image := TBitmapImage.Create(InstallerPage);
    PaintButton(Image.Bitmap, Name, Button.Caption);
    Index := Artwork.Add(Name);
    Artwork.Objects[Index] := Image;
  end;
  if Button.Tag <> Index + 1 then
  begin
    Button.Bitmap.Assign(TBitmapImage(Artwork.Objects[Index]).Bitmap);
    Button.Tag := Index + 1;
  end;
end;

function InstallerX(Value: Integer): Integer;
begin
  Result := (Value * InstallerPanel.ClientWidth) div InstallerDesignWidth;
end;

function InstallerY(Value: Integer): Integer;
begin
  Result := (Value * InstallerPanel.ClientHeight) div InstallerDesignHeight;
end;

procedure PlaceInstallerControl(Control: TControl; Left, Top, Width, Height: Integer);
begin
  Control.SetBounds(InstallerX(Left), InstallerY(Top), InstallerX(Width), InstallerY(Height));
end;

procedure SetToggleArtwork(Button: TBitmapButton; Selected: Boolean);
begin
  if Selected then
    SetButtonArtwork(Button, 'toggle-on')
  else
    SetButtonArtwork(Button, 'toggle-off');
end;

procedure SetAction(Button: TBitmapButton; const Name: String; Enabled: Boolean);
begin
  Button.Enabled := Enabled;
  if Enabled then
    SetButtonArtwork(Button, Name + '-' + PanelSuffix)
  else
    SetButtonArtwork(Button, Name + '-disabled-' + PanelSuffix);
end;

procedure RefreshDownload;
begin
  SetAction(DownloadButton, 'download', LineSeedSelected or GhostscriptSelected or EverythingSelected);
end;

procedure RefreshLicense;
begin
  SetToggleArtwork(AcceptToggle, LicenseAccepted);
  SetToggleArtwork(DeclineToggle, not LicenseAccepted);
  SetAction(InstallButton, 'install', LicenseAccepted);
end;

procedure ShowComponent(Toggle, Status: TBitmapButton; Row: TBitmapImage;
  Installed, Selected: Boolean);
begin
  Toggle.Enabled := not Installed;
  Status.Enabled := not Installed;
  Row.Enabled := not Installed;
  if Installed then
  begin
    Status.Caption := PanelText('ComponentInstalled');
    SetButtonArtwork(Status, 'status-present-' + PanelSuffix);
    Row.Cursor := crDefault;
  end
  else
  begin
    Status.Caption := PanelText('ComponentMissing');
    SetButtonArtwork(Status, 'status-missing-' + PanelSuffix);
    Row.Cursor := crHand;
  end;
  Toggle.Cursor := Row.Cursor;
  Status.Cursor := Row.Cursor;
  SetToggleArtwork(Toggle, Selected);
end;

procedure ShowComponents;
begin
  ShowComponent(LineSeedToggle, LineSeedStatus, LineSeedRow, LineSeedInstalled, LineSeedSelected);
  ShowComponent(GhostscriptToggle, GhostscriptStatus, GhostscriptRow,
    GhostscriptInstalled, GhostscriptSelected);
  ShowComponent(EverythingToggle, EverythingStatus, EverythingRow,
    EverythingInstalled, EverythingSelected);
  EverythingTail.Enabled := EverythingRow.Enabled;
  EverythingTail.Cursor := EverythingRow.Cursor;
  RefreshDownload;
end;

procedure DetectComponents;
begin
  LineSeedInstalled := DetectLineSeed;
  GhostscriptInstalled := DetectGhostscript;
  EverythingInstalled := DetectEverything;
  if LineSeedInstalled then LineSeedSelected := False;
  if GhostscriptInstalled then GhostscriptSelected := False;
  if EverythingInstalled then EverythingSelected := False;
end;

procedure RefreshComponentsOnActivate(Sender: TObject);
begin
  { The browser may return before the downloaded installer is run. }
  if InstallerCustomMode and RecheckOnReturn then
  begin
    DetectComponents;
    ShowComponents;
  end;
end;

procedure OpenOfficialPage(const Url: String);
var
  ErrorCode: Integer;
begin
  if ShellExec('open', Url, '', '', SW_SHOWNORMAL, ewNoWait, ErrorCode) then
    RecheckOnReturn := True
  else
    MsgBox(PanelText('ComponentOpenFailed') + #13#10 + Url, mbError, MB_OK);
end;

procedure ToggleOption(Button: TBitmapButton; var Selected: Boolean);
begin
  Selected := not Selected;
  SetToggleArtwork(Button, Selected);
  WizardForm.ActiveControl := Button;
  WindowsSendMessage(WizardForm.Handle, $0127, $00010001, 0);
end;

procedure SelectComponent(Sender: TObject);
begin
  if (Sender = LineSeedToggle) or (Sender = LineSeedStatus) then
  begin
    if LineSeedInstalled then Exit;
    ToggleOption(LineSeedToggle, LineSeedSelected);
  end
  else if (Sender = GhostscriptToggle) or (Sender = GhostscriptStatus) then
  begin
    if GhostscriptInstalled then Exit;
    ToggleOption(GhostscriptToggle, GhostscriptSelected);
  end
  else if (Sender = EverythingToggle) or (Sender = EverythingStatus) then
  begin
    if EverythingInstalled then Exit;
    ToggleOption(EverythingToggle, EverythingSelected);
  end;
  RefreshDownload;
end;

procedure DownloadSelectedComponent(Sender: TObject);
begin
  DetectComponents;
  ShowComponents;
  if LineSeedSelected then OpenOfficialPage(LineSeedUrl);
  if GhostscriptSelected then OpenOfficialPage(GhostscriptUrl);
  if EverythingSelected then OpenOfficialPage(EverythingUrl);
end;

procedure ToggleDesktop(Sender: TObject);
begin
  ToggleOption(DesktopToggle, DesktopSelected);
  if DesktopSelected then WizardSelectTasks('desktopicon')
  else WizardSelectTasks('!desktopicon');
end;

procedure ToggleStartMenu(Sender: TObject);
begin
  StartMenuSelectionTouched := True;
  ToggleOption(StartMenuToggle, StartMenuSelected);
  if StartMenuSelected then WizardSelectTasks('startmenuicon')
  else WizardSelectTasks('!startmenuicon');
end;

procedure ChooseLicense(Sender: TObject);
begin
  LicenseAccepted := Sender = AcceptToggle;
  RefreshLicense;
  WindowsSendMessage(WizardForm.Handle, $0127, $00010001, 0);
end;

procedure ShowPanelLanguage;
begin
  WizardForm.Caption := PanelText('InstallerTitle');
  RussianBackground.Visible := PanelLanguage = 'russian';
  EnglishBackground.Visible := not RussianBackground.Visible;
  DesktopToggle.Caption := PanelText('InstallerDesktop');
  StartMenuToggle.Caption := PanelText('InstallerStartMenu');
  DownloadButton.Caption := PanelText('ComponentDownload');
  AcceptToggle.Caption := PanelText('InstallerAccept');
  DeclineToggle.Caption := PanelText('InstallerDecline');
  InstallButton.Caption := PanelText('InstallerInstall');
  RussianTarget.Caption := PanelText('InstallerRussian');
  EnglishTarget.Caption := PanelText('InstallerEnglish');
  RussianTarget.Hint := RussianTarget.Caption;
  EnglishTarget.Hint := EnglishTarget.Caption;
  ShowComponents;
  RefreshLicense;
  WindowsSendMessage(WizardForm.Handle, $0127, $00010001, 0);
end;

procedure SelectLanguage(Sender: TObject);
var
  Language: String;
begin
  if Sender = RussianTarget then Language := 'russian' else Language := 'english';
  if PanelLanguage = Language then Exit;
  PanelLanguage := Language;
  ShowPanelLanguage;
  InstallerPanel.Update;
end;

procedure LeaveInstallerMode;
begin
  if not InstallerCustomMode then
    Exit;
  InstallerCustomMode := False;
  InstallerPanel.Visible := False;
  WizardForm.Width := OriginalWizardWidth;
  WizardForm.Height := OriginalWizardHeight;
  WizardForm.Position := poScreenCenter;
  WizardForm.OuterNotebook.Visible := True;
  WizardForm.MainPanel.Visible := True;
  WizardForm.Bevel.Visible := True;
  WizardForm.BackButton.Visible := True;
  WizardForm.NextButton.Visible := True;
  WizardForm.CancelButton.Visible := True;
  WizardForm.CancelButton.TabStop := OriginalCancelTabStop;
end;

function ContinueInNativeWizard: Boolean;
var
  Session: String;
begin
  { A direct interactive launch must still show the license. Only a live panel
    that accepted it and requested this language can hand off to the wizard. }
  Session := ExpandConstant('{param:VOVESESSION|}');
  Result := (Session <> '') and (Pos(',', Session) = 0) and
    (Session = GetEnv('VOVE_SETUP_SESSION')) and
    (ActiveLanguage = GetEnv('VOVE_SETUP_LANGUAGE')) and
    CheckForMutexes('Local\VOVE-Setup-' + Session);
end;

procedure InstallInSelectedLanguage;
var
  Session, Parameters, SelectedTasks: String;
  ErrorCode: Integer;
  Started: Boolean;
begin
  Session := ExtractFileName(ExpandConstant('{tmp}'));
  CreateMutex('Local\VOVE-Setup-' + Session);
  if DesktopSelected then SelectedTasks := 'desktopicon'
  else SelectedTasks := '!desktopicon';
  if StartMenuSelected then SelectedTasks := SelectedTasks + ',startmenuicon'
  else SelectedTasks := SelectedTasks + ',!startmenuicon';
  { Pass paths through the child process environment, never as shell syntax.
    /WAIT keeps the panel's session alive until the native wizard exits. }
  Parameters := '/D /V:OFF /S /C "start "" /WAIT "%VOVE_SETUP_FILE%" /CURRENTUSER /LANG=' +
    PanelLanguage + ' /DIR="%VOVE_SETUP_DIR%" /TASKS="' + SelectedTasks +
    '" /VOVESTARTMENU=' + IntToStr(Ord(StartMenuSelected)) + ' /VOVESESSION="%VOVE_SETUP_SESSION%""';
  InstallingInSelectedLanguage := True;
  Started := False;
  ErrorCode := 0;
  try
    if SetProcessVariable('VOVE_SETUP_SESSION', Session) and
       SetProcessVariable('VOVE_SETUP_LANGUAGE', PanelLanguage) and
       SetProcessVariable('VOVE_SETUP_FILE', ExpandConstant('{srcexe}')) and
       SetProcessVariable('VOVE_SETUP_DIR', WizardDirValue) then
    begin
      WizardForm.Hide;
      Started := Exec(ExpandConstant('{cmd}'), Parameters, ExpandConstant('{sys}'),
        SW_HIDE, ewWaitUntilTerminated, ErrorCode);
    end;
  finally
    SetProcessVariable('VOVE_SETUP_SESSION', '');
    SetProcessVariable('VOVE_SETUP_LANGUAGE', '');
    SetProcessVariable('VOVE_SETUP_FILE', '');
    SetProcessVariable('VOVE_SETUP_DIR', '');
    InstallingInSelectedLanguage := False;
  end;
  { Inno ignores Close when the native Cancel button cannot receive focus. }
  WizardForm.Show;
  if Started and ((ErrorCode = 0) or (ErrorCode = 2) or (ErrorCode = 5)) then
    WizardForm.Close
  else
    MsgBox(PanelText('InstallerRestartFailed') + #13#10 + IntToStr(ErrorCode), mbError, MB_OK);
end;

procedure InstallNow(Sender: TObject);
begin
  if not LicenseAccepted or InstallingInSelectedLanguage then Exit;
  if PanelLanguage <> ActiveLanguage then
  begin
    InstallInSelectedLanguage;
    Exit;
  end;
  LeaveInstallerMode;
  WizardForm.NextButton.OnClick(WizardForm.NextButton);
end;

function CreateArtworkButton(const Caption: String; Handler: TNotifyEvent): TBitmapButton;
begin
  Result := TBitmapButton.Create(InstallerPage);
  Result.Parent := InstallerPanel;
  Result.BackColor := clNone;
  Result.Stretch := True;
  Result.Caption := Caption;
  Result.Cursor := crHand;
  Result.OnClick := Handler;
end;

function CreateBackground: TBitmapImage;
begin
  Result := TBitmapImage.Create(InstallerPage);
  Result.Parent := InstallerPanel;
  Result.Stretch := True;
  Result.BackColor := PanelPaper;
end;

procedure ClickOptionRow(Sender: TObject);
var
  Toggle: TBitmapButton;
begin
  if Sender = DesktopRow then Toggle := DesktopToggle
  else if Sender = StartMenuRow then Toggle := StartMenuToggle
  else if Sender = GhostscriptRow then Toggle := GhostscriptToggle
  else if Sender = LineSeedRow then Toggle := LineSeedToggle
  else if (Sender = EverythingRow) or (Sender = EverythingTail) then Toggle := EverythingToggle
  else if Sender = AcceptRow then Toggle := AcceptToggle
  else if Sender = DeclineRow then Toggle := DeclineToggle
  else Exit;
  if not Toggle.Enabled then Exit;
  WizardForm.ActiveControl := Toggle;
  Toggle.OnClick(Toggle);
end;

function CreateOptionRow: TBitmapImage;
begin
  { A non-windowed hit area keeps the original graphic and a single tab stop. }
  Result := TBitmapImage.Create(InstallerPage);
  Result.Parent := InstallerPanel;
  Result.BackColor := clNone;
  Result.Cursor := crHand;
  Result.OnClick := @ClickOptionRow;
end;

procedure LayoutInstaller;
begin
  InstallerPanel.SetBounds(0, 0, WizardForm.ClientWidth, WizardForm.ClientHeight);
  RussianBackground.SetBounds(0, 0, InstallerPanel.ClientWidth, InstallerPanel.ClientHeight);
  EnglishBackground.SetBounds(0, 0, InstallerPanel.ClientWidth, InstallerPanel.ClientHeight);
  PlaceInstallerControl(DesktopRow, 34, 198, 470, 35);
  PlaceInstallerControl(StartMenuRow, 34, 233, 470, 35);
  PlaceInstallerControl(GhostscriptRow, 34, 352, 470, 55);
  PlaceInstallerControl(LineSeedRow, 34, 458, 470, 60);
  PlaceInstallerControl(EverythingRow, 34, 518, 470, 68);
  PlaceInstallerControl(EverythingTail, 34, 586, 376, 12);
  PlaceInstallerControl(AcceptRow, 34, 774, 368, 32);
  PlaceInstallerControl(DeclineRow, 34, 806, 368, 34);
  PlaceInstallerControl(DesktopToggle, 34, 198, 34, 34);
  PlaceInstallerControl(StartMenuToggle, 34, 233, 34, 34);
  PlaceInstallerControl(GhostscriptToggle, 34, 352, 34, 34);
  PlaceInstallerControl(LineSeedToggle, 34, 458, 34, 34);
  PlaceInstallerControl(EverythingToggle, 34, 518, 34, 34);
  PlaceInstallerControl(GhostscriptStatus, 156, 358, 110, 22);
  PlaceInstallerControl(LineSeedStatus, 226, 464, 110, 22);
  PlaceInstallerControl(EverythingStatus, 157, 524, 110, 22);
  PlaceInstallerControl(DownloadButton, 412, 586, 92, 30);
  PlaceInstallerControl(InstallerLicense, 38, 683, 464, 85);
  PlaceInstallerControl(AcceptToggle, 34, 774, 34, 34);
  PlaceInstallerControl(DeclineToggle, 34, 806, 34, 34);
  PlaceInstallerControl(InstallButton, 412, 800, 92, 30);
  PlaceInstallerControl(RussianTarget, 451, 8, 33, 28);
  PlaceInstallerControl(EnglishTarget, 486, 8, 45, 28);
end;

procedure EnterInstallerMode;
var
  AvailableHeight: Integer;
  AvailableWidth: Integer;
  NonClientHeight: Integer;
  NonClientWidth: Integer;
  TargetHeight: Integer;
  TargetWidth: Integer;
  WorkArea: TRect;
begin
  if InstallerCustomMode then
    Exit;
  InstallerCustomMode := True;
  if not SystemParametersInfo(48, 0, WorkArea, 0) then
  begin
    WorkArea.Left := 0;
    WorkArea.Top := 0;
    WorkArea.Right := GetSystemMetrics(0);
    WorkArea.Bottom := GetSystemMetrics(1);
  end;
  NonClientHeight := WizardForm.Height - WizardForm.ClientHeight;
  NonClientWidth := WizardForm.Width - WizardForm.ClientWidth;
  AvailableHeight := WorkArea.Bottom - WorkArea.Top - NonClientHeight - ScaleY(8);
  AvailableWidth := WorkArea.Right - WorkArea.Left - NonClientWidth - ScaleX(8);
  TargetHeight := ScaleY(InstallerDesignHeight);
  if TargetHeight > AvailableHeight then
    TargetHeight := AvailableHeight;
  TargetWidth := (TargetHeight * InstallerDesignWidth) div InstallerDesignHeight;
  if TargetWidth > AvailableWidth then
  begin
    TargetWidth := AvailableWidth;
    TargetHeight := (TargetWidth * InstallerDesignHeight) div InstallerDesignWidth;
  end;
  WizardForm.ClientWidth := TargetWidth;
  WizardForm.ClientHeight := TargetHeight;
  WizardForm.Left := WorkArea.Left +
    (WorkArea.Right - WorkArea.Left - WizardForm.Width) div 2;
  WizardForm.Top := WorkArea.Top +
    (WorkArea.Bottom - WorkArea.Top - WizardForm.Height) div 2;
  WizardForm.OuterNotebook.Visible := False;
  WizardForm.MainPanel.Visible := False;
  WizardForm.Bevel.Visible := False;
  WizardForm.BackButton.Visible := False;
  WizardForm.NextButton.Visible := False;
  { Keep the native Cancel button logically visible behind the opaque custom panel. Inno Setup
    ignores the title-bar Close command when its Cancel button is hidden. }
  WizardForm.CancelButton.Visible := True;
  WizardForm.CancelButton.TabStop := False;
  LayoutInstaller;
  DesktopSelected := WizardIsTaskSelected('desktopicon');
  StartMenuSelected := ShouldCreateStartMenuShortcut;
  if ExpandConstant('{param:VOVESTARTMENU|}') = '0' then StartMenuSelected := False
  else if ExpandConstant('{param:VOVESTARTMENU|}') = '1' then StartMenuSelected := True;
  if StartMenuSelected then WizardSelectTasks('startmenuicon')
  else WizardSelectTasks('!startmenuicon');
  SetToggleArtwork(DesktopToggle, DesktopSelected);
  SetToggleArtwork(StartMenuToggle, StartMenuSelected);
  DetectComponents;
  ShowPanelLanguage;
  InstallerPanel.Visible := True;
  InstallerPanel.BringToFront;
  WindowsSendMessage(WizardForm.Handle, $0127, $00010001, 0);
end;

procedure InitializeWizard;
var
  ComponentMask: Integer;
  FontLicense: AnsiString;
begin
  OriginalWizardWidth := WizardForm.Width;
  OriginalWizardHeight := WizardForm.Height;
  OriginalCancelTabStop := WizardForm.CancelButton.TabStop;
  StartMenuShortcutMigrationNeeded :=
    GetPreviousData('StartMenuShortcutPolicy', '') <> StartMenuShortcutPolicyVersion;
  StartMenuSelectionTouched := False;
  if WizardSilent then Exit;
  ResumeInstall := ContinueInNativeWizard;
  if ResumeInstall then Exit;
  ExtractTemporaryFiles('{tmp}\installer-*');
  RegularFontPath := LoadPanelFont('regular');
  BoldFontPath := LoadPanelFont('bold');
  if (RegularFontPath <> '') and (BoldFontPath <> '') then
    PanelFamily := 'VO-VE Setup Text'
  else
    PanelFamily := 'Segoe UI';
  Artwork := TStringList.Create;

  { Resolve shortcut tasks by name after the native tasks page initializes. }
  InstallerPage := CreateCustomPage(wpSelectTasks, 'VO-VE', 'View only - view everything');
  InstallerPanel := TPanel.Create(WizardForm);
  InstallerPanel.Parent := WizardForm;
  InstallerPanel.BevelOuter := bvNone;
  InstallerPanel.Color := PanelPaper;
  InstallerPanel.Visible := False;

  RussianBackground := CreateBackground;
  EnglishBackground := CreateBackground;
  { Share one PNG decode. A language switch never does file I/O for the page. }
  PrepareBitmap(RussianBackground.Bitmap, InstallerDesignWidth, InstallerDesignHeight, 'background');
  EnglishBackground.Bitmap.Assign(RussianBackground.Bitmap);
  PanelLanguage := 'russian';
  PaintPanel(RussianBackground.Bitmap);
  PanelLanguage := 'english';
  PaintPanel(EnglishBackground.Bitmap);
  PanelLanguage := ActiveLanguage;
  DesktopRow := CreateOptionRow;
  StartMenuRow := CreateOptionRow;
  GhostscriptRow := CreateOptionRow;
  LineSeedRow := CreateOptionRow;
  EverythingRow := CreateOptionRow;
  EverythingTail := CreateOptionRow;
  AcceptRow := CreateOptionRow;
  DeclineRow := CreateOptionRow;

  DesktopToggle := CreateArtworkButton('', @ToggleDesktop);
  StartMenuToggle := CreateArtworkButton('', @ToggleStartMenu);
  LineSeedToggle := CreateArtworkButton('LINE Seed JP', @SelectComponent);
  GhostscriptToggle := CreateArtworkButton('Ghostscript', @SelectComponent);
  EverythingToggle := CreateArtworkButton('Everything', @SelectComponent);
  LineSeedStatus := CreateArtworkButton('', @SelectComponent);
  GhostscriptStatus := CreateArtworkButton('', @SelectComponent);
  EverythingStatus := CreateArtworkButton('', @SelectComponent);
  DownloadButton := CreateArtworkButton('', @DownloadSelectedComponent);
  AcceptToggle := CreateArtworkButton('', @ChooseLicense);
  DeclineToggle := CreateArtworkButton('', @ChooseLicense);
  InstallButton := CreateArtworkButton('', @InstallNow);
  RussianTarget := CreateArtworkButton('', @SelectLanguage);
  RussianTarget.ShowHint := True;
  EnglishTarget := CreateArtworkButton('', @SelectLanguage);
  EnglishTarget.ShowHint := True;

  InstallerLicense := TNewMemo.Create(InstallerPage);
  InstallerLicense.Parent := InstallerPanel;
  InstallerLicense.ReadOnly := True;
  InstallerLicense.ScrollBars := ssVertical;
  InstallerLicense.Color := $00EAF9FF;
  InstallerLicense.Font.Name := 'Segoe UI';
  InstallerLicense.Font.Size := 9;
  if not LoadStringFromFile(ExpandConstant('{tmp}\installer-OFL.txt'), FontLicense) then
    RaiseException('Missing installer-OFL.txt');
  InstallerLicense.Text := WizardForm.LicenseMemo.Text + #13#10#13#10 +
    'VO-VE Setup Text (LINE Seed JP subset)' + #13#10 + UTF8Decode(FontLicense);

  ComponentMask := StrToIntDef(ExpandConstant('{param:VOVECOMPONENTS|2}'), 2);
  if (ComponentMask < 0) or (ComponentMask > 7) then
    ComponentMask := 2;
  LineSeedSelected := (ComponentMask mod 2) = 1;
  GhostscriptSelected := ((ComponentMask div 2) mod 2) = 1;
  EverythingSelected := ((ComponentMask div 4) mod 2) = 1;
  LicenseAccepted := False;

  WizardForm.OnActivate := @RefreshComponentsOnActivate;
end;

procedure DeinitializeSetup;
begin
  if Artwork <> nil then Artwork.Free;
  if (BoldFontPath <> '') and not RemoveFontResourceEx(BoldFontPath, PanelFontFlags, 0) then
    Log('Could not unload private bold font before process exit');
  if (RegularFontPath <> '') and not RemoveFontResourceEx(RegularFontPath, PanelFontFlags, 0) then
    Log('Could not unload private regular font before process exit');
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  SetPreviousData(PreviousDataKey, 'StartMenuShortcutPolicy',
    StartMenuShortcutPolicyVersion);
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpLicense) or (PageID = wpSelectDir) or
    (PageID = wpSelectProgramGroup) or (PageID = wpSelectTasks) or (PageID = wpReady);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := (InstallerPage = nil) or (CurPageID <> InstallerPage.ID) or LicenseAccepted;
end;

procedure CancelButtonClick(CurPageID: Integer; var Cancel, Confirm: Boolean);
begin
  Cancel := True;
  if InstallerCustomMode or
      ((InstallerPage <> nil) and (CurPageID = InstallerPage.ID)) then
    Confirm := False;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  { Inno forces wpReady if no other page was visible. Continue the single
    Install click only in the wizard launched by the accepted panel. }
  if ResumeInstall and (CurPageID = wpReady) then
  begin
    ResumeInstall := False;
    PostButtonClick(WizardForm.NextButton.Handle, $00F5, 0, 0);
  end;
  if (InstallerPage <> nil) and (CurPageID = InstallerPage.ID) then
    EnterInstallerMode
  else
    LeaveInstallerMode;
end;
