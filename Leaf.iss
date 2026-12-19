; Leaf.iss - Script do instalador do Leaf recorder (Inno Setup 6)
; Compilar:  ISCC.exe Leaf.iss   (gera Output\LeafSetup.exe)
; O AppId abaixo e gerado UMA vez e nunca deve mudar: e ele que o Windows
; usa para reconhecer atualizacoes e o desinstalador do mesmo programa.
; A cada versao nova, mude apenas o AppVersion.
; O app e compilado com runtime estatico (/MT no Release|x64), entao o
; instalador NAO precisa do vc_redist do Visual C++.

[Setup]
AppId={{6412ABF8-E9C5-416B-8911-790CB41A4BC3}
AppName=Leaf recorder
AppVersion=1.0.1
AppPublisher=Leaf
DefaultDirName={autopf}\Leaf recorder
DefaultGroupName=Leaf recorder
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
SetupIconFile=Leaf\resources\app.ico
UninstallDisplayIcon={app}\Leaf.exe
OutputDir=Output
OutputBaseFilename=LeafSetup
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "Criar atalho na area de trabalho"; GroupDescription: "Atalhos:"; Flags: unchecked

[InstallDelete]
; Limpa instalacoes antigas do Aero (o instalador antigo era 32 bits e ficava
; em Program Files (x86)\Aero) e os atalhos com o nome antigo.
Type: filesandordirs; Name: "{commonpf32}\Aero"
Type: filesandordirs; Name: "{commonpf}\Aero"
Type: files; Name: "{commonprograms}\Aero.lnk"
Type: files; Name: "{commondesktop}\Aero.lnk"
Type: files; Name: "{autodesktop}\Aero.lnk"

[Files]
Source: "Leaf.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Leaf recorder"; Filename: "{app}\Leaf.exe"
Name: "{autodesktop}\Leaf recorder"; Filename: "{app}\Leaf.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Leaf.exe"; Description: "Abrir o Leaf"; Flags: nowait postinstall skipifsilent
