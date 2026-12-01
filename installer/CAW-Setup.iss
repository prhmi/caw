; ============================================================================
;  CAW - Code Audio Workstation   |   Inno Setup 6 script
;
;  Do NOT compile this by hand first. Run  installer\1-PREPARE.bat  (fills the
;  "stage" and "redist" folders), then  installer\2-BUILD-INSTALLER.bat.
;  Output:  installer\Output\CAW-Setup-<version>.exe
; ============================================================================

#define AppName      "CAW"
#define AppFullName  "CAW - Code Audio Workstation"
#define AppVersion   "beta 0.0.57"
#define AppPublisher "Parham Izadyar"
#define AppExe       "caw.exe"

; Installer placed in installer\redist by 1-PREPARE.bat
#define VCRedistFile "vc_redist.x64.exe"

[Setup]
; Fixed GUID so a newer setup upgrades the old install. Never change it.
AppId={{6B0E3C1A-52D4-4F0B-9E27-CA57D0C0A001}
AppName={#AppFullName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
UninstallDisplayIcon={app}\{#AppExe}
SetupIconFile=..\res\caw.ico
OutputDir=Output
OutputBaseFilename=CAW-Setup-{#AppVersion}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Admin is needed for Program Files, and the VC++ runtime.
PrivilegesRequired=admin
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
; First page = Welcome page with the logo (rendered from logo.svg at every Windows scale: 100-250%) + About text (DisableWelcomePage defaults to yes in Inno 6)
DisableWelcomePage=no
; These custom wizard pictures are optional - if they are not next to this script (as .bmp files,
; made from res\logo.svg at each size Inno Setup wants) the Inno Setup default picture is used
; instead, so a missing file here cannot stop the build (the "could not read wizard-164.bmp" error).
#if FileExists(AddBackslash(SourcePath) + "wizard-164.bmp")
WizardImageFile=wizard-164.bmp,wizard-192.bmp,wizard-246.bmp,wizard-328.bmp,wizard-410.bmp
#endif
#if FileExists(AddBackslash(SourcePath) + "small-55.bmp")
WizardSmallImageFile=small-55.bmp,small-64.bmp,small-83.bmp,small-110.bmp,small-138.bmp
#endif
DisableProgramGroupPage=yes
; License / info pages (files are created by 1-PREPARE.bat)
LicenseFile=stage\LICENSES-READ-ME.txt
CloseApplications=yes
RestartApplications=no

; Each build may carry a different SuperCollider / Csound / libpd than a previous install (a
; rebuilt libscsynth, a different SC class-library version, a different Csound opcode set...).
; Inno Setup only OVERWRITES the files it lists in [Files]; it never deletes a file an older
; install left behind that the new one does not ship. A leftover DLL / class-library file mixed
; in with the new ones is exactly how the SuperCollider "There is a discrepancy" error (and
; similar Csound/PD mismatches) happens on a second install or an update. Wipe each engine folder
; completely before the new files land, so every install starts clean.
[InstallDelete]
; Only wipe the folder for an engine this run is actually about to (re)install - a "compact"
; reinstall that unticks SuperCollider/Pure Data/Csound must not delete a working copy of them.
Type: filesandordirs; Name: "{app}\SuperCollider"; Components: supercollider
Type: filesandordirs; Name: "{app}\PureData"; Components: puredata
Type: filesandordirs; Name: "{app}\Csound"; Components: csound
; Older CAW builds, or a normal (non-CAW) SuperCollider install, can leave a class-library cache
; or sclang.ini under the user profile - also a cause of "There is a discrepancy".
Type: filesandordirs; Name: "{localappdata}\SuperCollider"; Components: supercollider
Type: filesandordirs; Name: "{userappdata}\SuperCollider"; Components: supercollider

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

; Text of the first page (the logo is the picture on its left). %n = new line.
[Messages]
WelcomeLabel1=CAW - Code Audio Workstation
WelcomeLabel2=Version {#AppVersion}%n%nA simple audio workstation written in C++, with a focus on code-based compositions and audio programming.%n%nCsound, SuperCollider and Pure Data can run at the same time in one project, with data passing between them.%n%nVSTs and audio files run and modulated by CAW’s own code, with project export to a musical score%n%nParham Izadyar - parhamizadyar.net%n%nClick Next to continue.

; ---------------------------------------------------------------- components
; These are the checkboxes shown on the "Select Components" page.
[Components]
Name: "main";         Description: "CAW application (required)";                                         Types: full compact custom; Flags: fixed
Name: "supercollider"; Description: "SuperCollider runtime (sclang + libscsynth, for SuperCollider clips)"; Types: full
Name: "puredata";     Description: "Pure Data library (libpd, for Pure Data clips)";                      Types: full
Name: "csound";       Description: "Csound (private copy inside CAW, for Csound clips; no separate Csound install needed)"; Types: full
#if FileExists(AddBackslash(SourcePath) + "stage\ffmpeg.exe")
Name: "ffmpeg";       Description: "FFmpeg (optional, about 100 MB: only if MP3/FLAC export fails with the built-in encoder)"
#endif
Name: "examples";     Description: "Example Pure Data patches";                                           Types: full

[Types]
Name: "full";    Description: "Full installation"
Name: "compact"; Description: "Compact installation (CAW only)"
Name: "custom";  Description: "Custom installation"; Flags: iscustom

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"

; ---------------------------------------------------------------- files
[Files]
; --- CAW itself (MP3/FLAC export uses the built-in encoder; FFmpeg is an optional extra, see [Components])
Source: "stage\caw.exe";               DestDir: "{app}"; Components: main; Flags: ignoreversion
#if FileExists(AddBackslash(SourcePath) + "stage\ffmpeg.exe")
Source: "stage\ffmpeg.exe";            DestDir: "{app}"; Components: ffmpeg; Flags: ignoreversion
Source: "stage\ffmpeg-licenses\*";     DestDir: "{app}\ffmpeg-licenses"; Components: ffmpeg; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
#endif
Source: "stage\LICENSES-READ-ME.txt";  DestDir: "{app}"; Components: main; Flags: ignoreversion

; --- SuperCollider runtime  ->  {app}\SuperCollider\sclang.exe + libscsynth.dll (CAW looks exactly here)
Source: "stage\SuperCollider\*";       DestDir: "{app}\SuperCollider"; Components: supercollider; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; --- libpd  ->  {app}\PureData\libpd.dll + libwinpthread-1.dll (needs the patched platform.cpp)
Source: "stage\PureData\*";            DestDir: "{app}\PureData"; Components: puredata; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; --- Csound: a copy of a working Csound folder  ->  {app}\Csound\bin\csound.exe + csound64/csound7 DLL + plugins
Source: "stage\Csound\*";            DestDir: "{app}\Csound"; Components: csound; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; --- examples
Source: "stage\examples\*";            DestDir: "{app}\examples"; Components: examples; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; --- Microsoft runtime: unpacked to {tmp}, deleted after install
Source: "redist\{#VCRedistFile}"; DestDir: "{tmp}"; Flags: deleteafterinstall; Check: NeedVCRedist

[Icons]
Name: "{group}\{#AppName}";            Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"
Name: "{group}\Uninstall {#AppName}";  Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}";      Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

; ---------------------------------------------------------------- run
[Run]
; 1. Visual C++ 2015-2022 runtime (needed by caw.exe AND the SuperCollider runtime) - only if missing
Filename: "{tmp}\{#VCRedistFile}"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing Microsoft Visual C++ runtime..."; Flags: waituntilterminated; Check: NeedVCRedist

; 2. Offer to start CAW
Filename: "{app}\{#AppExe}"; Description: "Start {#AppName}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

; ---------------------------------------------------------------- code
[Code]
// True when the x64 Visual C++ 2015-2022 runtime is NOT installed yet.
function NeedVCRedist: Boolean;
var
  Installed: Cardinal;
begin
  Result := True;
  if RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) then
    Result := (Installed <> 1);
end;

[UninstallDelete]
; The engines are rebuilt copies (tools\windows\BUILD-*.bat), not Windows Installer components -
; make sure uninstall actually removes them instead of leaving an orphaned SuperCollider/Csound/PD.
Type: filesandordirs; Name: "{app}\SuperCollider"
Type: filesandordirs; Name: "{app}\PureData"
Type: filesandordirs; Name: "{app}\Csound"
Type: filesandordirs; Name: "{app}\examples"
Type: filesandordirs; Name: "{app}\ffmpeg-licenses"
