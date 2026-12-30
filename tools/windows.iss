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
