$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repo = Split-Path $PSScriptRoot
$dist = Join-Path $PSScriptRoot 'dist'
[void][IO.Directory]::CreateDirectory($dist)
$destination = Join-Path $dist 'Tinycast-Windows-x64.zip'
$temporary = Join-Path $dist ([Guid]::NewGuid().ToString() + '.zip')
$zip = [IO.Compression.ZipFile]::Open($temporary, [IO.Compression.ZipArchiveMode]::Create)
function Add-PackageEntry([string]$path, [string]$entry) {
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $path, $entry)
}
try {
    Add-PackageEntry (Join-Path $PSScriptRoot 'build\Tinycast.exe') 'Windows/Tinycast.exe'
    foreach ($file in 'LICENSE','NOTICE.md','docs/images/icon.png','Tinycast/Features/Emoji/Model/EmojiData.generated.swift') {
        Add-PackageEntry (Join-Path $repo $file) $file
    }
    foreach ($name in 'LICENSE','README','data.noun','index.noun','data.verb','index.verb','data.adj','index.adj','data.adv','index.adv') {
        Add-PackageEntry (Join-Path $PSScriptRoot "build\Dictionary\$name") ('Windows/Dictionary/' + $name)
    }
    foreach ($name in 'README.md','.clang-format','.gitattributes','build.cmd','Tinycast.manifest','Tinycast.rc','icon.ps1','dictionary.ps1','package.ps1','localize.py','release.ps1') {
        Add-PackageEntry (Join-Path $PSScriptRoot $name) ('Windows/' + $name)
    }
    foreach ($file in 'examples/colors/colors.cpp','examples/colors/extension.json') {
        Add-PackageEntry (Join-Path $PSScriptRoot $file) ('Windows/' + $file)
    }
    foreach ($file in 'Examples/colors.tcext/Contents/Windows/colors.exe','Examples/colors.tcext/Contents/Resources/extension.json') {
        Add-PackageEntry (Join-Path $PSScriptRoot ('build/' + $file)) ('Windows/' + $file)
    }
    foreach ($file in Get-ChildItem (Join-Path $PSScriptRoot 'i18n') -File) {
        Add-PackageEntry $file.FullName ('Windows/i18n/' + $file.Name)
    }
    foreach ($file in Get-ChildItem (Join-Path $PSScriptRoot 'src') -File) {
        if ($file.Extension -in '.cpp','.h') { Add-PackageEntry $file.FullName ('Windows/src/' + $file.Name) }
    }
} finally {
    $zip.Dispose()
}
Move-Item -Force -LiteralPath $temporary -Destination $destination
Write-Output $destination
