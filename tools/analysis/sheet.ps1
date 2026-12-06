param([string]$Dir,[string]$Out,[int]$From,[int]$To,[int]$Step)
Add-Type -AssemblyName System.Drawing
$files = @()
for ($f=$From; $f -le $To; $f+=$Step) { $p = Join-Path $Dir ("frame_{0:D6}.bmp" -f $f); if (Test-Path $p) { $files += $p } }
$cols=6; $w=320; $h=240; $rows=[math]::Ceiling($files.Count/$cols)
$bmp = New-Object System.Drawing.Bitmap ($cols*$w), ($rows*($h+16))
$g=[System.Drawing.Graphics]::FromImage($bmp); $g.Clear([System.Drawing.Color]::Black)
$font = New-Object System.Drawing.Font "Arial", 9
for ($i=0;$i -lt $files.Count;$i++){ $im=[System.Drawing.Image]::FromFile($files[$i]); $x=($i%$cols)*$w; $y=[math]::Floor($i/$cols)*($h+16)
 $g.DrawImage($im,$x,$y+16,$w,$h); $g.DrawString([IO.Path]::GetFileNameWithoutExtension($files[$i]),$font,[System.Drawing.Brushes]::White,$x,$y); $im.Dispose() }
$bmp.Save($Out,[System.Drawing.Imaging.ImageFormat]::Png)
