# Runs on Windows after the Release build of the app and packs what build-installer.sh needs from
# it into one file: the app's folder without debug symbols and what only a linker reads, the icon,
# the licence texts of the parts that this build fetched, and a list of the sources it was built
# from, by which build-installer.sh finds their commit.
#   collect.ps1 <out.tar>
param([Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
$windows = Split-Path $PSScriptRoot
$build = Join-Path $windows 'build'
$stage = Join-Path $build 'installer-input'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory "$stage\licences" | Out-Null

robocopy "$build\app\bin" "$stage\app" /E /XF *.pdb *.lib *.exp /NJH /NJS /NDL /NFL | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed: $LASTEXITCODE" }
Copy-Item "$build\msvc\kannu.ico" $stage

function Add-Text([string]$name, [string]$pattern) {
  $found = @(Get-Item $pattern)
  if ($found.Count -ne 1) { throw "$($found.Count) files match $pattern" }
  Copy-Item $found[0].FullName "$stage\licences\$name.txt"
}
$packages = "$build\packages"
Add-Text 'webrtc' "$build\deps\webrtc\*\LICENSE.md"
Add-Text 'libsecp256k1' "$build\deps\secp256k1\secp256k1-*\COPYING"
Add-Text 'windows-app-sdk' "$packages\Microsoft.WindowsAppSDK.WinUI.*\license.txt"
Add-Text 'windows-app-sdk-notices' "$packages\Microsoft.WindowsAppSDK.Base.*\NOTICE.txt"
Add-Text 'winui-notices' "$packages\Microsoft.WindowsAppSDK.WinUI.*\NOTICE.txt"
Add-Text 'webview2' "$packages\Microsoft.Web.WebView2.*\LICENSE.txt"
Add-Text 'webview2-notices' "$packages\Microsoft.Web.WebView2.*\NOTICE.txt"
Add-Text 'cppwinrt' "$packages\Microsoft.Windows.CppWinRT.*\LICENSE"
Add-Text 'windows-implementation-library' "$packages\Microsoft.Windows.ImplementationLibrary.*\LICENSE"

# Each source file with the name git has for its content, "blob <length>", a zero and the bytes
# in SHA-1, since these sources may have come here without git.
$root = Split-Path (Split-Path $windows)
$sha = [Security.Cryptography.SHA1]::Create()
$sources = foreach ($folder in 'src\apple\Kannu\Assets.xcassets', 'src\linux', 'src\windows') {
  Get-ChildItem -Recurse -File "$root\$folder" |
    Where-Object { $_.FullName -notlike "$root\src\*\build\*" } | ForEach-Object {
      $bytes = [IO.File]::ReadAllBytes($_.FullName)
      $head = [Text.Encoding]::ASCII.GetBytes("blob $($bytes.Length)`0")
      $sha.Initialize()
      $sha.TransformBlock($head, 0, $head.Length, $null, 0) | Out-Null
      $sha.TransformFinalBlock($bytes, 0, $bytes.Length) | Out-Null
      $name = [BitConverter]::ToString($sha.Hash).Replace('-', '').ToLower()
      "$name $($_.FullName.Substring($root.Length + 1).Replace('\', '/'))"
    }
}
[IO.File]::WriteAllLines("$stage\sources.txt", [string[]]$sources)

tar -cf $Out -C $stage app licences kannu.ico sources.txt
if ($LASTEXITCODE) { throw "tar failed: $LASTEXITCODE" }
"$((Get-ChildItem -Recurse -File "$stage\app").Count) files, $([math]::Round((Get-Item $Out).Length / 1MB)) MB in $Out"
