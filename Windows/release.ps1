# Creates a release feed locally. Requires a publisher-controlled RSA certificate.
[CmdletBinding(DefaultParameterSetName='Sign')]
param(
    [Parameter(Mandatory,ParameterSetName='Sign')][string]$Thumbprint,
    [Parameter(Mandatory,ParameterSetName='Sign')][uri]$BinaryUrl,
    [Parameter(Mandatory,ParameterSetName='SelfTest')][switch]$SelfTest,
    [string]$Directory
)
$ErrorActionPreference = 'Stop'
if (!$Directory) { $Directory = Join-Path $PSScriptRoot 'dist' }
if ($SelfTest) {
    $rsa = [Security.Cryptography.RSACng]::new(2048)
    $BinaryUrl = [uri]'https://example.invalid/Tinycast.exe'
} else {
    if ($BinaryUrl.Scheme -ne 'https' -or $BinaryUrl.UserInfo -or $BinaryUrl.Fragment) { throw 'Expected an HTTPS download URL.' }
    $thumb = $Thumbprint.Replace(' ', '')
    if ($thumb -notmatch '^[a-fA-F0-9]{40}$') { throw 'Expected the thumbprint of a certificate in CurrentUser\My.' }
    $cert = Get-Item -LiteralPath "Cert:\CurrentUser\My\$thumb"
    $rsa = [Security.Cryptography.X509Certificates.RSACertificateExtensions]::GetRSAPrivateKey($cert)
    if (!$rsa) { throw 'Missing RSA signing key.' }
}
try {
    $parameters = $rsa.ExportParameters($false)
    if ($rsa.KeySize -notin 2048,3072,4096 -or [Convert]::ToBase64String($parameters.Exponent) -ne 'AQAB') {
        throw 'Use an RSA key with 2048, 3072 or 4096 bits and exponent 65537.'
    }
    $source = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'src\updates.cpp')
    if ($source -notmatch 'buildNumber\s*=\s*(\d+)') { throw 'Missing build number.' }
    $build = [int]$Matches[1]
    $exe = Join-Path $PSScriptRoot 'build\Tinycast.exe'
    $digest = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
    $payload = [ordered]@{product='Tinycast.Windows.x64';build=$build;url=$BinaryUrl.AbsoluteUri;sha256=$digest} | ConvertTo-Json -Compress
    $signature = $rsa.SignData([Text.Encoding]::UTF8.GetBytes($payload),[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $feed = [ordered]@{manifest=$payload;signature=[Convert]::ToBase64String($signature)} | ConvertTo-Json -Compress
    $header = [byte[]]@()
    foreach ($n in 0x31415352,$rsa.KeySize,3,$parameters.Modulus.Length,0,0) { $header += [BitConverter]::GetBytes([int]$n) }
    $publicKey = [Convert]::ToBase64String([byte[]]($header + $parameters.Exponent + $parameters.Modulus))
    if ($SelfTest) {
        $doc = ConvertFrom-Json -InputObject $feed
        $hash = [Security.Cryptography.HashAlgorithmName]::SHA256
        $padding = [Security.Cryptography.RSASignaturePadding]::Pkcs1
        if (!$rsa.VerifyData([Text.Encoding]::UTF8.GetBytes($doc.manifest),[Convert]::FromBase64String($doc.signature),$hash,$padding)) {
            throw 'Release signature test failed.'
        }
        $bytes = [Convert]::FromBase64String($publicKey)
        if ($bytes.Length -ne 283 -or [BitConverter]::ToUInt32($bytes,0) -ne 0x31415352) {
            throw 'Unexpected key format.'
        }
        Write-Output "Verified signed release metadata for build $build with an ephemeral publisher."
        return
    }
    [void][IO.Directory]::CreateDirectory($Directory)
    [IO.File]::WriteAllText((Join-Path $Directory 'publisher.pub'),$publicKey)
    [IO.File]::WriteAllText((Join-Path $Directory 'release.json'),$feed)
    Copy-Item -LiteralPath $exe -Destination (Join-Path $Directory 'Tinycast.exe')
} finally {
    $rsa.Dispose()
}
