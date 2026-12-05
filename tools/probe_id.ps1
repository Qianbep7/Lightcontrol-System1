[Console]::OutputEncoding = [Text.Encoding]::UTF8
$OutputEncoding = [Text.Encoding]::UTF8
$devs = Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_0483' }
foreach ($d in $devs) {
    $mfg = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_Manufacturer' -ErrorAction SilentlyContinue).Data
    $bus = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_BusReportedDeviceDesc' -ErrorAction SilentlyContinue).Data
    Write-Output ("{0} | {1} | Mfg={2} | BusDesc={3}" -f $d.Class, $d.FriendlyName, $mfg, $bus)
}
