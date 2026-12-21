; Instalador do Gato de Mesa para Windows (Inno Setup 6).
; Gerar (no Prompt de Comando do Visual Studio, na pasta do repositório):
;   cmake -S native -B native\build && cmake --build native\build --config Release
;   iscc native\packaging\windows\gato-de-mesa.iss
; O resultado vai para native\packaging\windows\Output\GatoDeMesa-Setup-<versão>.exe

#define AppName "Gato de Mesa"
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define AppExe "gato-de-mesa.exe"
#ifndef BuildDir
  #define BuildDir "..\..\build\Release"
#endif

[Setup]
AppId={{6C1C7E0B-3F4E-4B8A-9C2D-6A7F0D3E5B21}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Gato de Mesa
AppCopyright=Gato de Mesa
VersionInfoVersion={#AppVersion}
VersionInfoDescription=Instalador do {#AppName}
; per user, no administrator needed; the user may still choose "for everyone"
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
WizardSizePercent=110
WizardImageFile=wizard.bmp,wizard-2x.bmp
WizardSmallImageFile=wizard-small.bmp,wizard-small-2x.bmp
WizardImageStretch=no
SetupIconFile=gato.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
OutputDir=Output
OutputBaseFilename=GatoDeMesa-Setup-{#AppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
; a running cat is closed before its files are replaced, and opened again after
AppMutex=GatoDeMesa.SingleInstance
CloseApplications=yes
RestartApplications=no
ShowLanguageDialog=no

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[CustomMessages]
ptbr.StartWithWindows=Abrir o gato quando o Windows iniciar
ptbr.OpenInstaller=Instalar a extensão do navegador (para o gato fechar as distrações)
ptbr.Launch=Abrir o {#AppName} agora
ptbr.Extras=Extras:

[Messages]
ptbr.WelcomeLabel2=Um gatinho que vive na sua área de trabalho, digita junto com você, caça o cursor e, no modo estudo, fecha as abas que tiram seu foco.%n%nClique em Avançar para continuar.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "startup"; Description: "{cm:StartWithWindows}"; GroupDescription: "{cm:Extras}"

[Files]
Source: "{#BuildDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BuildDir}\assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\..\..\extension\*"; DestDir: "{app}\extension"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\{#AppExe}"; Comment: "Um gatinho na sua mesa"
Name: "{autoprograms}\Instalar a extensão do Gato de Mesa"; Filename: "{app}\{#AppExe}"; Parameters: "--instalar"; IconFilename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\{#AppExe}"; Tasks: desktopicon
Name: "{userstartup}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\{#AppExe}"; Tasks: startup

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:Launch}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\{#AppExe}"; Parameters: "--instalar"; Description: "{cm:OpenInstaller}"; Flags: nowait postinstall skipifsilent unchecked
; an update from inside the app runs this installer with /SILENT after the cat has closed: open it again
Filename: "{app}\{#AppExe}"; Flags: nowait runasoriginaluser; Check: WizardSilent

[UninstallRun]
; the cat goes away before its files do
Filename: "{sys}\taskkill.exe"; Parameters: "/f /im {#AppExe}"; Flags: runhidden; RunOnceId: "StopCat"

[UninstallDelete]
Type: filesandordirs; Name: "{app}\assets"
Type: filesandordirs; Name: "{app}\extension"
