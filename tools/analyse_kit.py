import sys, numpy as np, matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
from scipy.io import wavfile
from scipy.signal import spectrogram
d=sys.argv[1]
names=["Kick","Snare","Rim","Clap","Low Tom","Mid Tom","High Tom","Closed Hat","Open Hat","Cymbal","Cowbell"]
gaps=[0.75 if n not in("Cymbal","Open Hat") else (2.2 if n=="Cymbal" else 1.0) for n in names]
sr,x=wavfile.read(f"{d}/kit_oneshots.wav"); x=x.astype(float)/2**31; m=x.mean(1)
t=0.1
for n,g in zip(names,gaps):
    seg=x[int(t*sr):int((t+g)*sr)]; ms=seg.mean(1)
    pk=20*np.log10(np.abs(seg).max()+1e-12)
    # duration until below -60 dB of peak
    env=np.abs(ms); thr=np.abs(ms).max()*1e-3; last=np.where(env>thr)[0][-1]/sr*1000
    S=np.abs(np.fft.rfft(ms*np.hanning(len(ms)))); f=np.fft.rfftfreq(len(ms),1/sr); cen=(S*f).sum()/S.sum()
    print(f"{n:11s} peak {pk:6.1f} dBFS  ~{last:5.0f} ms to -60dB  centroid {cen:6.0f} Hz  L/R {20*np.log10(np.abs(seg[:,0]).max()/np.abs(seg[:,1]).max()):+.1f} dB")
    t+=g
for fn in ("kit_oneshots","kit_demo_118bpm"):
    sr,y=wavfile.read(f"{d}/{fn}.wav"); y=y.astype(float)/2**31
    print(fn, "peak", round(20*np.log10(np.abs(y).max()),2), "dBFS", "max step", round(np.abs(np.diff(y,axis=0)).max(),3))
f_,t_,S=spectrogram(m,sr,nperseg=1024,noverlap=896)
plt.figure(figsize=(16,5)); plt.pcolormesh(t_,f_,10*np.log10(S+1e-14),shading="auto",vmin=-130,vmax=-30)
plt.yscale("symlog",linthresh=200); plt.ylim(20,22000)
t=0.1
for n,g in zip(names,gaps): plt.text(t,15000,n,color="w",fontsize=8); t+=g
plt.savefig(f"{d}/kit_oneshots_spec.png",dpi=70)
