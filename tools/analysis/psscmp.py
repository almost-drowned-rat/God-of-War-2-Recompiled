import os, sys, subprocess; sys.path.insert(0,'tools')
from gowdisc import Disc
# the disc images: GOW2_US_CHD / GOW2_EU_CHD
us=Disc(os.environ['GOW2_US_CHD'],'us/GODOFWAR.TOC',1654,2083872+267)
eu=Disc(os.environ['GOW2_EU_CHD'],'eu/GODOFWAR.TOC',1670,2081163,unit=2448)
for n in sys.argv[1:]:
    for R,d in (('us',us),('eu',eu)):
        fn=f'psscmp/{R}_{n}'; open(fn,'wb').write(d.read(n, d.files[n][0]))
        r=subprocess.run(['ffprobe','-v','error','-count_frames','-show_entries','stream=codec_type,nb_read_frames,duration','-show_entries','format=duration','-of','compact',fn],capture_output=True,text=True).stdout.strip().replace('\n',' | ')
        print(R, n, r)
