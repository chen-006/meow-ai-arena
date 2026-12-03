# 准备主持包的随附工具，仅在 tools 内下载与解包。
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$tools = Join-Path $PSScriptRoot 'tools'
$python = Join-Path $tools 'python'
$compilerArchive = Join-Path $tools 'w64devkit-x64.7z.exe'
$pythonUrl = 'https://www.python.org/ftp/python/3.13.9/python-3.13.9-embed-amd64.zip'
$compilerUrl = 'https://github.com/skeeto/w64devkit/releases/download/v2.11.0/w64devkit-x64-2.11.0.7z.exe'
$pythonHash = '91d828c2da3a029b41699e918674a0cb379c02cf20dab9c501306885f837402a'
$compilerHash = '54c2bb9962e8a30c8270e34c5efc3d5fee579f53087fa7d435b95fbba2af7b2b'

function Test-Python($directory) {
    foreach ($file in @('python.exe', 'python313.dll', 'python313.zip', 'python313._pth')) {
        if (-not (Test-Path -LiteralPath (Join-Path $directory $file) -PathType Leaf)) {
            return $false
        }
    }
    return $true
}

function Get-VerifiedDownload($url, $path, $expectedHash) {
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $path -TimeoutSec 180
    $algorithm = [Security.Cryptography.SHA256]::Create()
    $stream = [IO.File]::OpenRead($path)
    try {
        $actualHash = [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '')
    } finally {
        $stream.Dispose()
        $algorithm.Dispose()
    }
    if ($actualHash -ne $expectedHash) {
        throw "下载文件 SHA-256 不符，已弃用。来源：$url"
    }
}

$staging = $null
try {
    if ((Test-Python $python) -and (Test-Path -LiteralPath $compilerArchive -PathType Leaf)) {
        exit 0
    }
    if (-not [Environment]::Is64BitOperatingSystem) {
        throw '此包需要 64 位 Windows。'
    }
    [void][IO.Directory]::CreateDirectory($tools)
    if ((Get-Item -LiteralPath $tools -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw '包内的 tools 目录不能是链接或目录联接。'
    }
    $staging = Join-Path $tools ('.setup-' + [Guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($staging)

    if (-not (Test-Python $python)) {
        if (Test-Path -LiteralPath $python) {
            throw '包内的 tools\python 文件不齐。请移走此目录后重试。'
        }
        Write-Host '首次准备：正在获取官方 Python 3.13.9。'
        $archive = Join-Path $staging 'python-embed.zip'
        Get-VerifiedDownload $pythonUrl $archive $pythonHash
        $extracted = Join-Path $staging 'python'
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        [IO.Compression.ZipFile]::ExtractToDirectory($archive, $extracted)
        Set-Content -LiteralPath (Join-Path $extracted 'python313._pth') -Encoding Ascii -Value @(
            'python313.zip', '.', '..\..', '..\..\organizer'
        )
        if (-not (Test-Python $extracted)) {
            throw 'Python 解包后的必需文件不齐。'
        }
        try {
            [IO.Directory]::Move($extracted, $python)
        } catch {
            if (-not (Test-Python $python)) { throw }
        }
    }

    if (-not (Test-Path -LiteralPath $compilerArchive -PathType Leaf)) {
        Write-Host '首次准备：正在获取官方 w64devkit 2.11.0。'
        $download = Join-Path $staging 'w64devkit.7z.exe'
        Get-VerifiedDownload $compilerUrl $download $compilerHash
        try {
            [IO.File]::Move($download, $compilerArchive)
        } catch {
            if (-not (Test-Path -LiteralPath $compilerArchive -PathType Leaf)) { throw }
        }
    }
} catch {
    [Console]::Error.WriteLine("工具准备失败：$($_.Exception.Message)")
    [Console]::Error.WriteLine('请联网后重新运行同一条主持命令。')
    exit 1
} finally {
    if ($staging -and (Test-Path -LiteralPath $staging -PathType Container)) {
        $stagedDirectory = Get-Item -LiteralPath $staging -Force
        $resolvedTools = (Resolve-Path -LiteralPath $tools).ProviderPath
        $resolvedStaging = (Resolve-Path -LiteralPath $staging).ProviderPath
        if ([IO.Path]::GetDirectoryName($resolvedStaging) -eq $resolvedTools `
            -and $stagedDirectory.Name -cmatch '^\.setup-[0-9a-f]{32}$' `
            -and -not ($stagedDirectory.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            Remove-Item -LiteralPath $resolvedStaging -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}
