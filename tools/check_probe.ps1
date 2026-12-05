[Console]::OutputEncoding = [Text.Encoding]::UTF8
$OutputEncoding = [Text.Encoding]::UTF8
Write-Output "=== All HID vendor-defined devices ==="
Get-PnpDevice -PresentOnly -Class HIDClass | ForEach-Object {
    $hw = (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName 'DEVPKEY_Device_HardwareIds' -ErrorAction SilentlyContinue).Data
    if ($hw) {
        $ids = $hw -join ' ; '
        if ($ids -match 'VID_0483|VID_1A86|VID_0D28|VID_2E3C|VID_1209|VID_C251|VID_CAFE|CMSIS|DAP') {
            Write-Output ("MATCH: {0} | {1}" -f $_.FriendlyName, $ids)
        }
    }
}
Write-Output "=== USB devices with vendor strings ==="
Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match '^USB' } | ForEach-Object {
    $hw = (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName 'DEVPKEY_Device_HardwareIds' -ErrorAction SilentlyContinue).Data
    if ($hw) {
        $first = $hw[0]
        if ($first -match 'VID_(0483|1A86|0D28|2E3C|1209|C251|CAFE)') {
            Write-Output ("MATCH: {0} | {1}" -f $_.FriendlyName, $first)
        }
    }
}
Write-Output "=== COM ports ==="
[System.IO.Ports.SerialPort]::GetPortNames()
