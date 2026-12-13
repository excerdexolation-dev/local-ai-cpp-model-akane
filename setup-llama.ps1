# setup-llama.ps1 - downloads the llama.cpp server and a small GGUF model.
#
#   .\setup-llama.ps1                  # Llama 3.2 1B (the actual llama brain)
#   .\setup-llama.ps1 -Model qwen      # Qwen2.5 1.5B  (better at roleplay)
#   .\setup-llama.ps1 -Model tiny      # TinyLlama 1.1B (smallest)
#   .\setup-llama.ps1 -SkipRuntime     # only fetch the model
#
# Everything lands in .\llama\ and .\models\. Nothing is installed system-wide.

param(
    [ValidateSet("llama32", "qwen", "tiny")]
    [string]$Model = "llama32",
    [switch]$SkipRuntime
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$root      = Split-Path -Parent $MyInvocation.MyCommand.Path
$llamaDir  = Join-Path $root "llama"
$modelsDir = Join-Path $root "models"
New-Item -ItemType Directory -Force -Path $llamaDir, $modelsDir | Out-Null

function Fetch-Runtime {
    $serverExe = Join-Path $llamaDir "llama-server.exe"
    if (Test-Path $serverExe) {
        Write-Host "[=] llama-server.exe already present"
        return
    }

    Write-Host "[*] finding latest llama.cpp Windows CPU build..."
    # Newest releases first; the pinned "latest" release sometimes only holds a
    # nightly tag file, so scan until we find one that ships Windows binaries.
    $api = "https://api.github.com/repos/ggml-org/llama.cpp/releases?per_page=30"
    $releases = Invoke-RestMethod -Uri $api -Headers @{ "User-Agent" = "yandere-llama-setup" }

    $asset = $null
    $release = $null
    foreach ($rel in $releases) {
        $asset = $rel.assets |
            Where-Object { $_.name -match "bin-win-cpu-x64\.zip$" } |
            Select-Object -First 1
        if ($asset) { $release = $rel; break }
    }
    if (-not $asset) {
        foreach ($rel in $releases) {
            $asset = $rel.assets |
                Where-Object { $_.name -match "bin-win.*x64\.zip$" } |
                Select-Object -First 1
            if ($asset) { $release = $rel; break }
        }
    }
    if (-not $asset) { throw "No Windows x64 build found in recent llama.cpp releases." }

    Write-Host "[*] downloading $($asset.name) ($([math]::Round($asset.size / 1MB, 1)) MB)..."
    $zip = Join-Path $env:TEMP $asset.name
    Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zip -UseBasicParsing

    Write-Host "[*] extracting..."
    Expand-Archive -Path $zip -DestinationPath $llamaDir -Force
    Remove-Item $zip -Force

    # Some builds nest the binaries; flatten them into .\llama.
    $found = Get-ChildItem $llamaDir -Recurse -Filter "llama-server.exe" | Select-Object -First 1
    if ($found -and $found.DirectoryName -ne $llamaDir) {
        Write-Host "[*] flattening $($found.DirectoryName)"
        Get-ChildItem $found.DirectoryName -File | ForEach-Object {
            Move-Item -Path $_.FullName -Destination (Join-Path $llamaDir $_.Name) -Force
        }
    }
    if (-not (Test-Path $serverExe)) { throw "llama-server.exe still missing after extraction." }
    Write-Host "[+] llama.cpp ready"
}

$modelTable = @{
    tiny = @{
        url  = "https://huggingface.co/TheBloke/TinyLlama-1.1B-Chat-v1.0-GGUF/resolve/main/tinyllama-1.1b-chat-v1.0.Q4_K_M.gguf"
        file = "tinyllama-1.1b-chat-v1.0.Q4_K_M.gguf"
        note = "TinyLlama 1.1B (llama architecture, fast on CPU)"
    }
    qwen = @{
        url  = "https://huggingface.co/Qwen/Qwen2.5-1.5B-Instruct-GGUF/resolve/main/qwen2.5-1.5b-instruct-q4_k_m.gguf"
        file = "qwen2.5-1.5b-instruct-q4_k_m.gguf"
        note = "Qwen2.5 1.5B Instruct (best small roleplay model)"
    }
    llama32 = @{
        url  = "https://huggingface.co/bartowski/Llama-3.2-1B-Instruct-GGUF/resolve/main/Llama-3.2-1B-Instruct-Q4_K_M.gguf"
        file = "Llama-3.2-1B-Instruct-Q4_K_M.gguf"
        note = "Llama 3.2 1B Instruct (~770 MB, actual llama)"
    }
}

function Fetch-Model([string]$key) {
    $entry = $modelTable[$key]
    $dest  = Join-Path $modelsDir $entry.file
    if (Test-Path $dest) {
        Write-Host "[=] model already present: $($entry.file)"
        return $true
    }
    # On a default run, reuse whatever model is already installed. If the user
    # explicitly asked for a different one, download that one.
    if (-not $script:ModelExplicit) {
        $existing = Get-ChildItem $modelsDir -Filter *.gguf -ErrorAction SilentlyContinue |
                    Select-Object -First 1
        if ($existing) {
            Write-Host "[=] using existing model: $($existing.Name)"
            return $true
        }
    }

    Write-Host "[*] downloading $($entry.note)..."
    try {
        Invoke-WebRequest -Uri $entry.url -OutFile $dest -UseBasicParsing
    } catch {
        if (Test-Path $dest) { Remove-Item $dest -Force }
        Write-Warning "download failed: $($_.Exception.Message)"
        return $false
    }

    $size = (Get-Item $dest).Length
    if ($size -lt 50MB) {
        Remove-Item $dest -Force
        Write-Warning "downloaded file looked too small ($([math]::Round($size/1MB,1)) MB)."
        return $false
    }
    Write-Host "[+] model ready: $($entry.file) ($([math]::Round($size/1MB,1)) MB)"
    return $true
}

Write-Host ""
Write-Host "  yandere-llama / brain install" -ForegroundColor Magenta
Write-Host "  -----------------------------" -ForegroundColor DarkGray

if (-not $SkipRuntime) { Fetch-Runtime }

# The official llama.cpp Windows builds are MSVC builds; without the VC++
# runtime they exit with 0xC0000135 before printing anything.
function Ensure-VCRuntime {
    if (Test-Path (Join-Path $env:WINDIR "System32\vcruntime140.dll")) { return }
    Write-Host "[*] Visual C++ runtime missing, installing it..."
    try {
        winget install --id Microsoft.VCRedist.2015+.x64 --accept-source-agreements `
            --accept-package-agreements --silent | Out-Null
        Write-Host "[+] VC++ runtime installed"
    } catch {
        Write-Warning "Could not install the VC++ runtime automatically. If llama-server exits immediately, install: https://aka.ms/vs/17/release/vc_redist.x64.exe"
    }
}
if (-not $SkipRuntime) { Ensure-VCRuntime }

$script:ModelExplicit = $PSBoundParameters.ContainsKey("Model")
$ok = Fetch-Model $Model
if (-not $ok -and $Model -ne "tiny") {
    Write-Warning "falling back to TinyLlama."
    $ok = Fetch-Model "tiny"
}
if (-not $ok) { throw "Could not download a model. Check your connection, or drop a .gguf into .\models\ yourself." }

Write-Host ""
Write-Host "Done. Start her with:  .\run.bat" -ForegroundColor Magenta
Write-Host "(she launches llama-server automatically on 127.0.0.1:8091)" -ForegroundColor DarkGray
Write-Host ""
