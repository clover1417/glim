[Setup]
AppId=org.glim.dictionary
AppName=Glim
AppVersion={#Version}
DefaultDirName={localappdata}\Programs\Glim
PrivilegesRequired=lowest
ArchitecturesAllowed={#Platform}
ArchitecturesInstallIn64BitMode={#Platform}
OutputDir=..\delivery
OutputBaseFilename=glim-{#Version}-windows-{#Arch}-setup
UninstallDisplayIcon={app}\bin\glimw.exe
Compression=lzma2/normal
SolidCompression=yes

[Files]
Source: "..\dist\Glim\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{userprograms}\Glim"; Filename: "{app}\bin\glimw.exe"

[Code]
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Key, Command: String;
begin
  if CurUninstallStep = usUninstall then begin
    Key := 'Software\Microsoft\Windows\CurrentVersion\Run';
    if RegQueryStringValue(HKCU, Key, 'Glim', Command) and
       (CompareText(Command, ExpandConstant('"{app}\bin\glimw.exe" serve')) = 0) then
      RegDeleteValue(HKCU, Key, 'Glim');
  end;
end;
