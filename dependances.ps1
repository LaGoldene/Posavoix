# Récupère les bibliothèques dans .deps, aux versions exactes utilisées par le studio (environ 230 Mo).
# Lancer : powershell -ExecutionPolicy Bypass -File dependances.ps1
param ([string] $Dossier = (Join-Path $PSScriptRoot '.deps'))
$ErrorActionPreference = 'Stop'

function Get-Source ([string] $Name, [string] $Url, [string] $Commit) {
    $folder = Join-Path $Dossier $Name
    if (Test-Path $folder) { Write-Host "$Name : déjà là"; return }
    New-Item -ItemType Directory -Force $folder | Out-Null
    # Un numéro de version complet désigne un contenu précis : personne ne peut le remplacer par autre chose.
    foreach ($step in @(@('init', '-q'), @('remote', 'add', 'origin', $Url), @('fetch', '-q', '--depth', '1', 'origin', $Commit), @('checkout', '-q', 'FETCH_HEAD'))) {
        git -C $folder @step
        if ($LASTEXITCODE -ne 0) { throw "Échec pour $Name : git $step" }
    }
    Write-Host "$Name : prêt"
}

Get-Source 'tracktion_engine' 'https://github.com/Tracktion/tracktion_engine.git' 'b0c7dd090a56b27fe01bb394617891906eb34daf'
$tracktion = Join-Path $Dossier 'tracktion_engine'
if (-not (Test-Path (Join-Path $tracktion 'modules\juce\CMakeLists.txt'))) {
    # Tracktion donne une adresse SSH, qui demande un compte GitHub : on prend la même en https.
    git -C $tracktion submodule init modules/juce
    git -C $tracktion config submodule.modules/juce.url 'https://github.com/juce-framework/JUCE.git'
    git -C $tracktion submodule update --depth 1 modules/juce
    if ($LASTEXITCODE -ne 0) { throw 'Échec pour JUCE' }
}

Get-Source 'asio' 'https://github.com/audiosdk/asio.git' '496a0765b8bb9c26f764f22f9a9712a937177db2'

$rnnoise = Join-Path $Dossier 'rnnoise'
if (-not (Test-Path $rnnoise)) {
    $archive = Join-Path $Dossier 'rnnoise-0.2.tar.gz'
    [Net.ServicePointManager]::SecurityProtocol = 'Tls12'
    Invoke-WebRequest 'https://github.com/xiph/rnnoise/releases/download/v0.2/rnnoise-0.2.tar.gz' -OutFile $archive -UseBasicParsing
    if ((Get-FileHash $archive -Algorithm SHA256).Hash -ne '90FCE4B00B9FF24C08DBFE31B82FFD43BAE383D85C5535676D28B0A2B11C0D37') { throw 'RNNoise : fichier différent de celui attendu' }
    & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $Dossier      # celui de Windows, pas celui de Git
    if ($LASTEXITCODE -ne 0) { throw 'RNNoise : archive illisible' }
    Rename-Item (Join-Path $Dossier 'rnnoise-0.2') 'rnnoise'
    Remove-Item $archive
}

Write-Host 'Tout est prêt.'
