# Windows client verification

Run on an isolated windows desktop with a signed-in test user. The test moves the mouse, presses Alt, F6 and F8, and captures the visible screen. Close other apps. Keep the desktop unlocked.

Download the Glim-Windows and helpers-windows artifacts of the same desktops run. Place their ZIPs and tests/desktops/run.py from that commit in a new folder in the guest. The release ZIP ships without the input and page helpers. Install python 3 or use python's embeddable windows package in a separate directory.

In powershell, from that folder:

```powershell
$os = Get-CimInstance Win32_OperatingSystem
$os | Format-List Caption, Version, BuildNumber, ProductType, OSArchitecture
if ($os.ProductType -ne 1 -or (Get-Process -Id $PID).SessionId -eq 0) {
    throw 'Use a signed-in Windows client desktop.'
}
if ([System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') {
    throw 'Use an x64 Windows guest to measure native x64 behavior.'
}
Expand-Archive .\Glim-Windows.zip .\test
Expand-Archive .\helpers-windows.zip .\test\Glim\bin
$env:GLIM_PICTURES = "$PWD\evidence"
python -X utf8 .\run.py .\test\Glim\bin windows
if ($LASTEXITCODE) { throw "Desktop suite exited $LASTEXITCODE" }
Get-Item .\evidence\windows-copied.png, .\evidence\windows-screen.png
```

Record the client build number, app and helper checksums, and the result of each of the 16 checks. Inspect windows-copied.png for the expanded translation copied by Alt+F8 and windows-screen.png for Settings.

The input helper clicks the test page and reports the foreground process. During the two-window check, the smaller window must keep the keyboard while glim reads the larger one underneath the pointer. The Settings check waits for its window, activates the title bar if needed, verifies the foreground process and takes a screenshot. Its logged time includes activation. This measures whether Settings opens and can receive focus. It does not measure automatic focus on launch.

This evaluation used microsoft x64 installation media and separate, offline, disposable QEMU/KVM VMs with no host disk passthrough. Boot firmware: OVMF Secure Boot with microsoft certificates, TPM 2.0 from swtpm. Each VM had four cores and a 1920x1080 display. Windows 10 received 3072 MiB RAM, windows 11 received 4096 MiB. The harness checked sys.getwindowsversion().product_type == 1, the expected windows build, AMD64 architecture, and the Explorer desktop before starting the test. Glim and its helpers ran from a clean extracted copy in a path containing spaces.

| Client media | Build | ISO SHA-256 |
|---|---|---|
| Windows 10 Enterprise Evaluation 22H2 | 19045.2006 | ef7312733a9f5d7d51cfa04ac497671995674ca5e1058d5164d6028f0938d668 |
| Windows 11 Enterprise LTSC Evaluation 2024 | 26100.1742 | 67cec5865eaa037a72ddc633a717a10a2bed50778862267223ddb9c60ef5da68 |
