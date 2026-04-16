# start-agent.ps1
# Brings up Ollama (if not already) and the CortexLink file-polling daemon.
# Run from the repo root: `.\scripts\start-agent.ps1`

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot

Write-Host "[cortex] repo root: $RepoRoot"

# 1. Ollama — start the background service if it isn't running.
$ollama = Get-Process -Name "ollama" -ErrorAction SilentlyContinue
if (-not $ollama) {
    Write-Host "[cortex] launching ollama serve in background"
    Start-Process -WindowStyle Hidden -FilePath "ollama" -ArgumentList "serve"
    Start-Sleep -Seconds 2
}

# 2. Confirm the model is present.
$Cfg = Get-Content "$RepoRoot\config\cortexlink.json" | ConvertFrom-Json
$modelName = $Cfg.ollama_model
$tags = ollama list 2>$null
if ($tags -notmatch [regex]::Escape($modelName)) {
    Write-Host "[cortex] pulling $modelName (first run, ~5 GB)"
    ollama pull $modelName
}

# 3. Ensure the shared config exists in C:\CortexLink.
$ConfigDir = "C:\CortexLink"
if (-not (Test-Path $ConfigDir)) { New-Item -ItemType Directory -Path $ConfigDir | Out-Null }
$TargetCfg = Join-Path $ConfigDir "cortexlink.json"
if (-not (Test-Path $TargetCfg)) {
    Copy-Item "$RepoRoot\config\cortexlink.json" $TargetCfg
    Write-Host "[cortex] seeded $TargetCfg"
}

# 4. Ensure the IPC directory the mod writes to exists. Even if the server
#    hasn't started yet, the daemon creates it on boot so writes don't race.
$IpcRoot = $Cfg.ipc_root
foreach ($sub in @("in", "out", "agents")) {
    $p = Join-Path $IpcRoot $sub
    if (-not (Test-Path $p)) { New-Item -ItemType Directory -Path $p -Force | Out-Null }
}
Write-Host "[cortex] ipc_root: $IpcRoot"

# 5. Activate the venv if present; create it if not.
$VenvActivate = Join-Path $RepoRoot "agent\.venv\Scripts\Activate.ps1"
if (-not (Test-Path $VenvActivate)) {
    Write-Host "[cortex] creating venv"
    & py -3.12 -m venv (Join-Path $RepoRoot "agent\.venv")
    & (Join-Path $RepoRoot "agent\.venv\Scripts\python.exe") -m pip install --upgrade pip
    & (Join-Path $RepoRoot "agent\.venv\Scripts\pip.exe") install -r (Join-Path $RepoRoot "agent\requirements.txt")
}
. $VenvActivate

# 6. Launch the daemon.
Set-Location (Join-Path $RepoRoot "agent")
python run.py
