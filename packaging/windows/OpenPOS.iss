; Instalador de Windows que compila OpenPOS en la PC destino (hace falta internet):
;   1. Instala MSYS2 en C:\msys64 si no está (si ya está, lo reutiliza).
;   2. Con pacman instala compilador, CMake, Qt6, OpenSSL, libpq, QtKeychain, ZXing-cpp y git.
;   3. Clona el repo en <carpeta>\OpenPOS y lo compila (packaging/windows/install.sh).
; Así el botón Configuración de tienda -> Actualizar funciona igual que en Linux.
; Correr el instalador encima de una instalación existente actualiza (respaldando la base).
; Compilar: iscc packaging\windows\OpenPOS.iss  (sale en build-win\)

#define RepoUrl "https://github.com/Josyrus/OpenPOS.git"

[Setup]
; No cambiar AppId: es lo que hace que correrlo otra vez reemplace la instalación existente.
AppId={{B514B3A5-F394-45AD-8F28-3BCF7A12F74B}
AppName=OpenPOS
AppVersion={#Trim(FileRead(FileOpen(SourcePath + "..\..\VERSION")))}
AppPublisher=OpenPOS
; Por usuario y sin admin: el botón Actualizar tiene que poder escribir en el clon.
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\OpenPOS
DefaultGroupName=OpenPOS
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\build-win
OutputBaseFilename=OpenPOS-setup
SetupIconFile=OpenPOS.ico
UninstallDisplayIcon={app}\OpenPOS\build\OpenPOS.exe
; Los datos (%LOCALAPPDATA%\OpenPOS) no están en la carpeta de instalación: desinstalar no los borra.

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "install.sh"; Flags: dontcopy

[Icons]
Name: "{group}\OpenPOS"; Filename: "{app}\OpenPOS\build\OpenPOS.exe"
Name: "{group}\Desinstalar OpenPOS"; Filename: "{uninstallexe}"
Name: "{autodesktop}\OpenPOS"; Filename: "{app}\OpenPOS\build\OpenPOS.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\OpenPOS\build\OpenPOS.exe"; Description: "{cm:LaunchProgram,OpenPOS}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; El clon y lo compilado (MSYS2 se queda: puede usarlo otra cosa).
Type: filesandordirs; Name: "{app}\OpenPOS"

[Code]
const
  Msys = 'C:\msys64';

function Unix(const S: String): String;
begin
  Result := S;
  StringChangeEx(Result, '\', '/', True);
end;

// Corre bash de MSYS2 en UCRT64 con una ventana de consola visible, para que se vea el avance.
function Bash(const Args: String): Boolean;
var
  ResultCode: Integer;
begin
  Result := Exec(Msys + '\usr\bin\env.exe', 'MSYSTEM=UCRT64 /usr/bin/bash -l ' + Args, '',
                 SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode) and (ResultCode = 0);
end;

// Todo antes de copiar archivos: si algo falla, el instalador se detiene con el mensaje y no deja accesos rotos.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
  Script: String;
begin
  Result := '';
  if not FileExists(Msys + '\usr\bin\bash.exe') then begin
    WizardForm.PreparingLabel.Caption := 'Descargando MSYS2...';
    try
      DownloadTemporaryFile('https://github.com/msys2/msys2-installer/releases/latest/download/msys2-x86_64-latest.exe',
                            'msys2.exe', '', nil);
    except
      Result := 'No se pudo descargar MSYS2: ' + GetExceptionMessage;
      Exit;
    end;
    WizardForm.PreparingLabel.Caption := 'Instalando MSYS2 en ' + Msys + '...';
    if not Exec(ExpandConstant('{tmp}\msys2.exe'), 'in --confirm-command --accept-messages --root ' + Unix(Msys),
                '', SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then begin
      Result := 'No se pudo instalar MSYS2 en ' + Msys + '.';
      Exit;
    end;
  end;

  WizardForm.PreparingLabel.Caption := 'Actualizando MSYS2...';
  Bash('-c "pacman -Syu --noconfirm"'); // la 1a vez puede actualizar solo el núcleo y salir: la 2a termina
  if not Bash('-c "pacman -Syu --noconfirm"') then begin
    Result := 'No se pudo actualizar MSYS2 (pacman -Syu). Revisa la conexión a internet.';
    Exit;
  end;

  WizardForm.PreparingLabel.Caption := 'Descargando y compilando OpenPOS (puede tardar varios minutos)...';
  ExtractTemporaryFile('install.sh');
  Script := Unix(ExpandConstant('{tmp}\install.sh'));
  if not Bash('"' + Script + '" "' + Unix(ExpandConstant('{app}')) + '" "{#RepoUrl}"') then
    Result := 'No se pudo compilar OpenPOS: el error quedó en ' + Msys + '\tmp\openpos-install.log. Corrígelo y vuelve a correr el instalador.';
end;
