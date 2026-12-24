#!/usr/bin/env python3
"""Timbre match: per-point gain between our guitar and the reference guitar band, as a linear-phase FIR.
Resolution: smoothing = max(1/48 oct, 20 Hz) over 80 Hz-6 kHz, dense 1/96 oct grid, gain per point weighted by
cross-song consistency and capped at +-12 dB, fading to 0 dB outside the band. FIR 8192 taps @ 48 kHz.
This is the offline model of AS Tonal Trim's Match mode (plugins/native/tonaltrim, match_geometry.h): the grid, the
smoothing width, the level normalisation and the cap are the same numbers there; change both or neither."""
import sys, json, glob, subprocess, numpy as np
from scipy.signal import welch
from scipy.interpolate import interp1d
SR=48000; NP=32768; LO,HI=80.0,6000.0; CAP=12.0; TAPS=8192   # CAP = the plugin's default match_range
GRID=np.geomspace(LO,HI,int(np.log2(HI/LO)*96)+1)             # 1/96 oct, ~600 points
def load(p):
    raw=subprocess.run(["ffmpeg","-v","error","-i",p,"-ar",str(SR),"-ac","1","-f","f32le","-"],capture_output=True,check=True).stdout
    return np.frombuffer(raw,dtype=np.float32).astype(np.float64)
# Smoothing bandwidth in Hz: max(1/48 oct, 20 Hz), the plugin's kMatchSmoothOctaves / kMatchSmoothMinHz. 20 Hz (it was
# 10) is still far below the 65 Hz spacing of the harmonics of a drop-C guitar's lowest note: timbre, not pitch.
def width(c): return max(c*(2**(1/96)-2**(-1/96)), 20.0)
# How much a point is trusted, from the spread (std, dB) of the references there: 1 where they agree within 3 dB
# (songs differ 2-3 dB between themselves anyway), falling off only above that, 0.5 at 5 dB. It was
# 1/(1+(spread/2)^2), whose mean over the grid was 0.35: no filter could then bring the mean error under about 2 dB.
AGREE_DB=3.0
def weight(spread): return 1/(1+(np.maximum(spread-AGREE_DB,0.0)/2.0)**2)
def ltas(x):
    f,P=welch(x,SR,nperseg=NP); out=np.empty(len(GRID))
    for i,c in enumerate(GRID):
        w=width(c)/2; m=(f>=c-w)&(f<c+w); out[i]=P[m].mean() if m.any() else P[np.argmin(abs(f-c))]
    return 10*np.log10(out+1e-20)
def normalise(db):   # same mean power in band = same loudness over the guitar band
    return db-10*np.log10(np.mean(10**(db/10)))
def target(quiet_json, ref_glob):
    q=json.load(open(quiet_json)); curves=[]
    for p in sorted(glob.glob(ref_glob)):
        nm=p.split("/")[-1][:20]; x=load(p)
        c=np.mean([10**(ltas(x[int(a*SR):int(b*SR)])/10) for a,b in q[nm][:3]],axis=0)
        curves.append(normalise(10*np.log10(c)))
    C=np.array(curves); return np.median(C,axis=0), C.std(axis=0)
def fir_from_gain(g_db):
    """g_db on GRID (outside the band: fades to 0). Zero-phase magnitude sampled on the FFT grid, windowed, centred."""
    f=np.fft.rfftfreq(TAPS,1/SR); fade=np.clip(np.minimum(np.log2(np.maximum(f,1)/(LO/1.4)),np.log2((HI*1.4)/np.maximum(f,1)))/0.485,0,1)
    gi=interp1d(GRID,g_db,bounds_error=False,fill_value=(g_db[0],g_db[-1]))(f)*fade
    mag=10**(gi/20); h=np.fft.irfft(mag,TAPS); h=np.roll(h,TAPS//2)*np.hanning(TAPS)
    return h
def design(ours_wav, tgt, spread, name):
    x,sr=__import__("soundfile").read(ours_wav,dtype="float64",always_2d=True); m=x.mean(axis=1)
    o=normalise(ltas(m)); diff=tgt-o
    w=weight(spread)                                            # consistent points (spread <= 3 dB) count fully
    g=np.clip(diff*w,-CAP,CAP)
    k=max(3,int(len(GRID)/60)|1); g=np.convolve(np.pad(g,(k//2,k//2),mode="edge"),np.ones(k)/k,mode="valid")   # light extra smoothing
    h=fir_from_gain(g)
    return o,g,h
if __name__=="__main__":
    import soundfile as sf
    # usage: timbre_match.py "REF_GLOB" QUIET_JSON OUT_TARGET_JSON  (the glob is quoted)
    ref_glob,quiet_json,out_json=sys.argv[1:4]
    tgt,spread=target(quiet_json,ref_glob)
    # The AS Tonal Trim Match target file (match_target.h): the grid, the level in dB and the weight of
    # each point (weight() above, the one design() uses: a point on which the references disagree by more
    # than 3 dB counts for less; plain 1 where they agree).
    w=weight(spread); print(f"weight: mean {w.mean():.2f} min {w.min():.2f} max {w.max():.2f} | points at 1.0: {(w>=1).sum()}/{len(w)}")
    json.dump({"bands_hz":GRID.tolist(),"db":tgt.tolist(),"weight":w.tolist()},open(out_json,"w"))
    for name,wav in (("base","../gtrwork/gtr-base/Bounced Files/gtr-base-164_01.wav"),("riff","../gtrwork/gtr-riff/Bounced Files/gtr-riff-164_01.wav")):
        o,g,h=design(wav,tgt,spread,name); sf.write(f"ir_{name}.wav",h.astype(np.float32),SR,subtype="FLOAT")
        x,_=sf.read(wav,dtype="float64",always_2d=True); y=np.stack([np.convolve(x[:,c],h,mode="same") for c in range(2)],1)
        after=normalise(ltas(y.mean(axis=1)))
        e0=np.abs(tgt-o); e1=np.abs(tgt-after)
        print(f"{name}: pontos {len(GRID)} | erro medio ao alvo {e0.mean():.2f} -> {e1.mean():.2f} dB | maximo {e0.max():.1f} -> {e1.max():.1f} dB | ganho do filtro min {g.min():+.1f} max {g.max():+.1f} dB")
        np.save(f"gain_{name}.npy",np.stack([GRID,g]))
