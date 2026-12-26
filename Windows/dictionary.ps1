$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = Join-Path $PSScriptRoot 'resources\wordnet.zip'
$destination = Join-Path $PSScriptRoot 'build\Dictionary'
[void][IO.Directory]::CreateDirectory($destination)
$files = @('LICENSE','README','data.noun','index.noun','data.verb','index.verb','data.adj','index.adj','data.adv','index.adv')
if (Test-Path -LiteralPath $archive) {
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
    if ($hash -ne 'cbda5ea6eef7f36a97a43d4a75f85e07fccbb4f23657d27b4ccbc93e2646ab59') { throw 'Unexpected WordNet data archive' }
    $zip = [IO.Compression.ZipFile]::OpenRead($archive)
    try {
        foreach ($name in $files) {
            $entry = $zip.GetEntry("wordnet/$name")
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,(Join-Path $destination $name),$true)
        }
    } finally {
        $zip.Dispose()
    }
} else {
    # A portable release already contains the original data files beside the executable.
    foreach ($name in $files) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "Dictionary\$name") -Destination $destination
    }
}
