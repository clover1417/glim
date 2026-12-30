# Build both downloads from the same untouched tree. Exercise a per-user install.
$ErrorActionPreference = "Stop"
$arch = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString().ToLowerInvariant()
$platform = if ($arch -eq 'arm64') { 'arm64' } else { 'x64compatible' }
$version = (Select-String -Path build/CMakeCache.txt '^CMAKE_PROJECT_VERSION:STATIC=(.*)$').Matches.Groups[1].Value
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Missing Glim version' }
$compiler = "$env:RUNNER_TEMP\inno"
$bootstrap = "$compiler.exe"
Invoke-WebRequest 'https://github.com/jrsoftware/issrc/releases/download/is-6_5_4/innosetup-6.5.4.exe' -OutFile $bootstrap
if ((Get-FileHash $bootstrap).Hash -ne 'fa73bf47a4da250d185d07561c2bfda387e5e20db77e4570004cf6a133cc10b1') {
    throw 'Inno Setup checksum mismatch'
}
function Install-Silently($exe, $destination) {
    $result = Start-Process $exe -Wait -PassThru -ArgumentList "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER /DIR=""$destination"""
    if ($result.ExitCode) { throw "Installation failed: $exe ($($result.ExitCode))" }
}
Install-Silently $bootstrap $compiler
New-Item -ItemType Directory delivery | Out-Null
& "$compiler\ISCC.exe" "/DArch=$arch" "/DVersion=$version" "/DPlatform=$platform" tools/windows.iss
if ($LASTEXITCODE) { throw 'Installer build failed' }
$zip = "delivery/Glim-Windows-$arch.zip"
[IO.Compression.ZipFile]::CreateFromDirectory("$PWD\dist", "$PWD\$zip")
Expand-Archive $zip "$env:RUNNER_TEMP\portable"
$installed = "$env:RUNNER_TEMP\Installed Glim"
Install-Silently "$PWD\delivery\glim-$version-windows-$arch-setup.exe" $installed
foreach ($root in "$env:RUNNER_TEMP\portable\Glim", $installed) {
    Get-ChildItem dist/Glim -Recurse -File | ForEach-Object {
        $file = [IO.Path]::GetRelativePath("$PWD\dist\Glim", $_.FullName)
        if ((Get-FileHash -LiteralPath $_.FullName).Hash -ne (Get-FileHash -LiteralPath "$root\$file").Hash) {
            throw "Changed during packaging: $file"
        }
    }
    & "$root\bin\glim.exe" --help
    if ($LASTEXITCODE) { throw "Glim did not start: $root" }
}
Copy-Item build/glim-test-*.exe "$installed\bin"
