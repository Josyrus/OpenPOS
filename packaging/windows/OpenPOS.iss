; Instalador de Windows: copia OpenPOS ya compilado (build-win\OpenPOS, lo arma packaging/windows/build.sh). No necesita internet.
; Correrlo encima de una instalación existente la actualiza (respaldando la base). El botón Configuración de tienda ->
; Actualizar lo descarga y lo corre con /SILENT /REABRIR=1.
; Compilar: iscc packaging\windows\OpenPOS.iss  (sale en build-win\)

[Setup]
; No cambiar AppId: es lo que hace que correrlo otra vez reemplace la instalación existente.
AppId={{B514B3A5-F394-45AD-8F28-3BCF7A12F74B}
AppName=OpenPOS
AppVersion={#Trim(FileRead(FileOpen(SourcePath + "..\..\VERSION")))}
AppPublisher=OpenPOS
; Por usuario y sin admin: el botón Actualizar instala sin pedir permisos.
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\OpenPOS
DefaultGroupName=OpenPOS
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\build-win
OutputBaseFilename=OpenPOS-setup
SetupIconFile=OpenPOS.ico
UninstallDisplayIcon={app}\OpenPOS.exe
; Los datos (%LOCALAPPDATA%\OpenPOS) no están en la carpeta de instalación: desinstalar no los borra.

[Languages]
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\..\build-win\OpenPOS\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[InstallDelete]
; Hasta la 1.0.5 se compilaba aquí. Lo compilado se quita para que un acceso directo viejo no abra esa versión.
Type: filesandordirs; Name: "{app}\OpenPOS\build"

[Icons]
Name: "{group}\OpenPOS"; Filename: "{app}\OpenPOS.exe"
Name: "{group}\Desinstalar OpenPOS"; Filename: "{uninstallexe}"
Name: "{autodesktop}\OpenPOS"; Filename: "{app}\OpenPOS.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\OpenPOS.exe"; Description: "{cm:LaunchProgram,OpenPOS}"; Flags: nowait postinstall skipifsilent
; Desde el botón Actualizar: volver a abrirlo.
Filename: "{app}\OpenPOS.exe"; Flags: nowait; Check: FromApp

[Registry]
; Si se encendió en Configuración -> Sistema, desinstalar quita el inicio automático.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "OpenPOS"; Flags: uninsdeletevalue dontcreatekey

[UninstallDelete]
; El clon de las versiones hasta la 1.0.5 (MSYS2 se queda: puede usarlo otra cosa).
Type: filesandordirs; Name: "{app}\OpenPOS"

[Code]
function FromApp: Boolean;
begin
  Result := ExpandConstant('{param:REABRIR|0}') = '1';
end;

// Encima de una instalación existente: respaldar la base antes de tocar nada. Desde el botón ya la respaldó la app.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
  Exe: String;
begin
  Result := '';
  if FromApp then Exit;
  Exe := ExpandConstant('{app}\OpenPOS.exe');
  if not FileExists(Exe) then Exe := ExpandConstant('{app}\OpenPOS\build\OpenPOS.exe');
  if not FileExists(Exe) then Exit;
  // 1 = no se pudo respaldar. Otro código (p. ej. le falta una DLL) es una instalación dañada: reinstalar la arregla.
  if Exec(Exe, '--backup "' + ExpandConstant('{localappdata}\OpenPOS\backups') + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode)
     and (ResultCode = 1) then
    Result := 'No se pudo respaldar la base de datos, así que no se instaló nada. Si usas una base central, revisa que el servidor esté encendido.';
end;
