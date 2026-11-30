$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

python -m pip install -e ".[ui,build]"
python -m PyInstaller --noconfirm --clean --onedir --windowed --name HumanAssetBaker --add-data "sphysics/workers;sphysics/workers" --add-data "config.example.json;." humanasset_app.py

Write-Host ""
Write-Host "Built: $Root\dist\HumanAssetBaker\HumanAssetBaker.exe"
Write-Host "Provider Python environments/checkpoints remain external and are configured in the base JSON."
