# Tabella dei verdetti
#   iwlwifi   Intel 7265/8265/9260/9560/AX200/AX201/AX210  -> ok
#   mt76      MediaTek MT7921/MT7922                      -> ok
#   rtw89     Realtek RTL8852AE/BE (kernel >= 5.16)        -> ok
#   rtw88     Realtek RTL8822CE/BE                         -> ok
#   ath9k_htc dongle USB AR9271                            -> ok (la certezza)
#   ath10k    Qualcomm QCA6174/QCNFA344A                   -> no (quattro fasi nel firmware)
#   qcacld    Qualcomm WCN6855/FastConnect                 -> no (la radio del telefono)
#   brcmfmac  Broadcom BCM43xx                             -> no
#
# Uso: tasto destro -> "Esegui con PowerShell", oppure:
#   powershell -ExecutionPolicy Bypass -File detect.ps1
# Non richiede privilegi di amministratore e non modifica nulla.

$ErrorActionPreference = 'SilentlyContinue'
Write-Host "=== Schede Wi-Fi visibili a Windows ===" -ForegroundColor Cyan

$adapters = Get-NetAdapter -Physical | Where-Object {
    $_.PhysicalMediaType -match '802.11|Wireless' -or
    $_.InterfaceDescription -match 'Wi-Fi|Wireless|WLAN|802\.11'
}

if (-not $adapters) {
    Write-Host "Get-NetAdapter non ha restituito scheda wireless; provo netsh..." -ForegroundColor Yellow
    netsh wlan show drivers
    exit
}

$adapters | Format-List Name, InterfaceDescription, DriverProvider, DriverVersion | Out-String | Write-Host

Write-Host "=== Verdetto ===" -ForegroundColor Cyan
foreach ($a in $adapters) {
    $name = "$($a.InterfaceDescription) $($a.DriverProvider)"
    $verdict = switch -Regex ($name) {
        'Intel.*(AX2\d\d|9560|9462|9260|8265|7265)'      { 'ok  - iwlwifi (mac80211, la scelta migliore)' }
        'MediaTek.*(MT7921|MT7922)'                      { 'ok  - mt76 (mac80211)' }
        'Realtek.*(8852|8851)'                            { 'ok  - rtw89 (serve kernel >= 5.16)' }
        'Realtek.*(8822|8821|8723)'                       { 'ok  - rtw88 (mac80211)' }
        'Qualcomm.*(QCA61|QCA6174|QCNFA344|QCNFA435)'     { 'NO  - ath10k: quattro fasi nel firmware' }
        'Qualcomm.*(WCN68|FastConnect|QCA6490)'           { 'NO  - qcacld: la radio del telefono' }
        'Broadcom'                                        { 'NO  - brcmfmac: fullmac' }
        default                                           { '?   - venditore non riconosciuto: serve il driver Linux' }
    }
    Write-Host ("{0}: {1}" -f $a.InterfaceDescription, $verdict)
}

Write-Host ""
Write-Host "Se il verdetto e' NO o '?': dongle USB AR9271 (ath9k_htc) e il PC torna utilizzabile." -ForegroundColor Yellow
Write-Host "Riferimento: host/windows.md e host/linux.md" -ForegroundColor DarkGray
