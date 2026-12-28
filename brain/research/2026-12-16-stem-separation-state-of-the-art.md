# Stem separation: state of the art and a measured run (2026-12-16)

Status: draft. Personal / non-commercial use only (weights licence unclear,
see `brain/models/htdemucs-4s.md`, ADR-0328).

## Landscape (from the previous researcher's findings; not re-verified here)

- HT Demucs (hybrid time + spectrogram transformer) is the open reference;
  code MIT, weights licence unclear (trained with MUSDB, research data).
- Band-split RoFormer family leads recent benchmarks; weights vary in licence.
- Moises and similar services are proprietary; nothing to read or port.
- Training data matters more than the algorithm.

## Measured here

Machine: dev box, 16 threads CPU only, 61 GB RAM. Package `demucs-onnx` 0.3.5
(PyPI; onnxruntime 1.32, numpy only, no torch; venv 202 MB, Python 3.14.4).
Model `htdemucs_6s` fp32, downloaded by the package from
`StemSplitio/htdemucs-6s-onnx` on Hugging Face (247 MB cache). Run with
`OMP_NUM_THREADS=4 nice -n 19`.

| Song | Length | Wall | Peak RSS |
|---|---|---|---|
| Slipknot - Duality (48 kHz, 24-bit) | 214.5 s | 1:36 | 6.3 GB |
| Gojira - Stranded (48 kHz, 16-bit) | 272.4 s | 2:11 | 8.2 GB |

Output: six stereo 16-bit WAV at the input rate (48 kHz), same length.
Reconstruction (input minus sum of the six stems): -23.0 dB (Slipknot) and
-24.6 dB (Gojira) relative to the input RMS; best gain of the sum 1.000 / 1.008;
the sum can exceed full scale (peak 1.015 / 1.334).

Guitar stem vs mix (mono, 8192-point PSD): guitar level relative to the mix
is -4 to -8 dB per band in 100 Hz-5 kHz; 5-7 kHz -20 / -12.5 dB; 7-12 kHz
-28 to -34 dB. Guitar energy share 40-100 Hz -12.9 / -17.8 dB, above 8 kHz
-43.6 / -48 dB re the stem's total. Drums-guitar correlation 0.20 / 0.06
(envelope 0.08 / -0.14). Slipknot: "other" is empty (-80 dB), so the model
put everything melodic in guitar; vocals -21.5 dB.

Listening clips (60-90 s): `~/stems-referencia/ouvir/`.
Not determined: listening judgement, effect of input normalisation (not
varied), speed with other thread counts.

## Round 2: better guitar and drums separators (2026-12-16)

Question: is there an open CPU-runnable separator better than `htdemucs_6s`
for guitar and drums stems of reference songs? Same machine (16 threads, 61 GB,
CPU only), `nice -n 19`, 4 threads, new venv `~/venv-sep2`
(Python 3.14.4, torch 2.15.0+cpu from download.pytorch.org/whl/cpu,
audio-separator 0.49.1, demucs-onnx; venv 1.7 GB, weights 0.8 GB). Excerpt
60-120 s of each song (full songs would exceed the 10 min tool limit for the
guitar model). Outputs: `~/stems-referencia2/<model>/<song>/`,
clips `~/stems-referencia2/ouvir/`.

### Literature / landscape (sources read today; SDR as the authors or MVSEP state it)

- MVSEP guitar table (https://mvsep.com/algorithms/17): Demucs4HT 6 stems 5.22
  guitar SDR; MDX23C 2024.06 6.34; MelRoformer 7.02; BSRoformer (viperx) 7.16;
  ensemble BS+Mel 7.51; BS Roformer SW 9.05 (MVSEP service, weights not stated
  as public). MVSEP news 64: https://mvsep.com/news/64.
- Open guitar weights found: `becruily/mel-band-roformer-guitar` (HF, 45.1 MB,
  Mel-Band RoFormer, dim 256, depth 4, 44.1 kHz; no model card, no SDR, no
  licence; author says "free for non-commercial use, can add licence if needed",
  HF discussion 9, https://huggingface.co/becruily/mel-band-roformer-guitar);
  `listra92/MyModels` lead/rhythm (ckpt name says sdr 3.22, OpenRAIL++, not
  tried); `sevagh/gaborformer` 6s (guitar 6.84 uSDR on MoisesDB-30, 347 M
  params, weights non-commercial, not tried).
- No guitar model is in audio-separator's model list (only the Demucs
  `htdemucs_6s`); ZFTurbo's MSST pretrained list has no guitar model either
  (https://github.com/ZFTurbo/Music-Source-Separation-Training/blob/main/docs/pretrained_models.md).
  The becruily model is loaded by the SESA / melband-roformer-infer registries.
- Drums (ZFTurbo list, MUSDB drums SDR): HTDemucs4 FT drums 11.13, SCNet XL IHF
  11.81, BS Roformer 11.61 (all above htdemucs_6s ~10.2 Multisong).
  `StemSplitio/htdemucs-ft-drums-onnx`: ONNX of the ft drums specialist, 316 MB,
  MIT tag (repo), drums 10.11 median MUSDB18-HQ. DrumSep (kick/snare/toms/hh/
  ride/crash) splits a DRUM STEM, never a mix ("All models work only with the
  drum track", https://mvsep.com/algorithms/29); `MDX23C-DrumSep-aufr33-jarredou`
  (438 MB, SDR kick 14.5, snare 9.8, toms 10.6; upstream repo
  github.com/jarredou/models is gone, no licence: treat as non-commercial).
- Weight licences: htdemucs weights tagged MIT by mirrors but the Meta repo
  discussion (HF adefossez/HTDemucs #1) is unanswered about research-only
  (MUSDB); becruily guitar unlicensed non-commercial; DrumSep unlicensed.
  Personal use only, as in the first note.

### Measured here (Slipknot - Duality, 60-120 s, mono PSD 8192)

Guitar (dB re the mix band; baseline = htdemucs_6s from round 1, same excerpt):

| Band | htdemucs_6s | becruily Mel-RoFormer |
|---|---|---|
| 40-100 Hz | -10.4 | -21.0 (10.6 dB less bass leak) |
| 100-500 | -5.1 | -6.5 |
| 500-2k | -8.3 | -6.7 |
| 2-5 kHz | -5.3 | -4.1 |
| 5-7 kHz | -22.0 | -18.8 (+3.2) |
| 7-9 kHz | -30.9 | -25.0 (+5.9) |
| 9-12 kHz | -34.0 | -31.8 |

Share of stem energy above 5 kHz: -32.3 dB -> -28.5 dB. Correlation of the
two guitar stems 0.874 (same material, so mostly the same signal).
Correlation with the htdemucs_6s vocals stem 0.168 -> 0.201 (not better),
with bass 0.281 -> 0.155 (better), with drums 0.200 -> 0.195 (same).
These cross-correlations use the OTHER model's vocals/bass stems (the
becruily model has only guitar), so the vocals figure is not a clean
leakage measure. Cost: 269 s wall for 60 s of audio (4.5x slower than real
time at overlap 4, 4 threads, nice 19), peak RSS 2.0 GB.
Inference script (own, not a package): `audio_separator`'s `MelBandRoformer`
class plus the yaml of the repo; the class ignores `mlp_expansion_factor`
from the config, so it must be patched to 1 or `load_state_dict` fails.

Drums (same excerpt): htdemucs_ft drums specialist (ONNX, 34 s wall incl. the
316 MB download, 6.6 GB RSS) vs htdemucs_6s drums: correlation 0.968;
band levels re mix identical within 0.6 dB (kick 40-100 Hz -5.9 vs -5.6;
snare 150-250 -6.9 vs -6.7; crack 2-5k -8.8 vs -8.2; hats 7-12k -2.0 both);
correlation with htdemucs_6s vocals/bass/guitar stems 0.09 / 0.05 / 0.18
(was 0.10 / 0.07 / 0.20). No audible-metric gain from the ft model.
DrumSep (audio-separator, CPU, 5:35 for 60 s, 1.6 GB RSS) on that drum stem,
spectral centroids: kick 230 Hz, toms 264 Hz, snare 1.4 kHz, ride 5.3 kHz,
crash 5.8 kHz, hh 6.8 kHz; ride is nearly empty (-53 dBFS). audio-separator
peak-normalises each output file by default, so the per-piece levels and the
reconstruction error (+2.9 dB, i.e. the sum is not the input) are not valid;
rerun with `--normalization 1.0` if the sum must close. A first DrumSep run on
the full mix (wrong input) returned about the whole mix (sum -0.2 dB re mix):
never feed it a mix.

Gojira - Stranded, same excerpt (becruily 381 s wall, 2.0 GB; machine busier):
htdemucs_6s vs becruily, dB re mix: 40-100 Hz -26.8 / -28.0; 2-5k -5.1 / -4.4;
5-7k -17.8 / -14.0 (+3.8); 7-9k -35.0 / -49.2 (14 dB LESS); 9-12k -37.0 /
-54.4. Correlation of the two stems 0.939; with htdemucs_6s vocals 0.217 /
0.280 (worse), bass 0.071 / 0.086. So on Gojira the becruily model keeps more
5-7 kHz but removes almost everything above 7 kHz; the gain is song-dependent
and above 7 kHz it is worse.

### Verdict

- Guitar: mixed, not a clear win (Slipknot better, Gojira loses >7 kHz). Slipknot: 10.6 dB less
  40-100 Hz bass leak and 3-6 dB more 5-9 kHz content kept; still only -19 /
  -25 dB re mix at 5-7 / 7-9 kHz, so the owner's "no usable 5-9 kHz" is
  reduced, not solved. Not tested: listening judgement (clips written),
  whether the extra 5-9 kHz is guitar fizz or cymbal/vocal bleed, vocal bleed
  with a same-model vocals stem. Licence: non-commercial, personal use only.
- Drums: no gain from htdemucs_ft over htdemucs_6s (0.968 correlated, same
  bands). The useful new thing is DrumSep per-piece stems (kick/snare/hh), for
  matching kick or snare separately, at 5 min per minute of audio.
- Not tried: BS-Roformer SW (MVSEP, 9.05 guitar), SCNet XL IHF drums
  (11.81), gaborformer 6s, listra92 lead/rhythm.

## Baixo vs referências (2026-12-20)

Os diretórios `stems-referencia*` não existem mais; usei os stems htdemucs_6s da rodada 1
em `~/sep2-work/base_{bass,drums,guitar,other,vocals}_{slipknot,gojira}_60-120.wav`
(trecho 60-120 s, 48 kHz) e `slipknot_60-120.wav` / `gojira_60-120.wav` como mix.
Nenhuma separação nova rodada. Método: ffmpeg ebur128 (LUFS integrado) e PSD Welch 8192 Hann,
soma por banda, dB re a mesma banda da mix (script no scratchpad, não commitado).
Nossa mix: stems renderizados (não separados), 55 s, números do dono.

| | Nossa | Slipknot | Gojira |
|---|---|---|---|
| LUFS mix | -9,9 | -10,5 | -6,0 |
| LUFS baixo (re mix) | -22,4 (-12,5) | -21,7 (-11,2) | -13,8 (-7,8) |
| LUFS bateria (re mix) | -15,8 (-5,9) | -18,7 (-8,2) | -12,8 (-6,8) |
| LUFS guitarra (re mix) | -11,3 (-1,4) | -16,0 (-5,5) | -12,3 (-6,3) |
| Baixo 20-60 | -21,8 | -9,2 | -9,2 |
| Baixo 60-160 | -5,0 | -5,3 | -2,4 |
| Baixo 160-500 | -13,5 | -14,1 | -16,7 |
| Baixo 0,5-2k | -18,6 | -24,3 | -33,5 |
| Baixo 2-6k | -33,2 | -27,2 | -43,6 |
| Baixo 6-16k | -56,3 | -39,0 | -52,6 |
| Bateria 20-60 / 60-160 | -0,0 / -7,2 | -3,0 / -8,0 | -0,7 / -5,8 |
| Guitarra 20-60 / 60-160 | -16,9 / -3,0 | -11,4 / -6,3 | -33,3 / -11,8 |
| Guitarra 160-500 / 0,5-2k | -2,0 / -1,3 | -3,9 / -7,1 | -3,3 / -6,8 |

Conclusão: o nosso baixo está ~12 dB abaixo das duas referências em 20-60 Hz (a diferença
mais clara); igual ao Slipknot e 2,6 dB abaixo do Gojira em 60-160; igual (±0,6 / +3) em
160-500; mais médio-agudo que as duas em 0,5-2k (+5,7 / +15). Em 2-16k os stems de referência
são só limite superior (vazamento), então não se conclui nada ali.
Confiança: média para 20-60 e 60-160, baixa para 160-500 e acima.
Controle de vazamento (limitado): coerência ponderada por potência entre o stem de baixo e o de
bateria em 20-60 Hz = 0,02 (Slipknot) e 0,00 (Gojira); baixo vs guitarra 160-500 = 0,09 / 0,17;
60-160 = 0,22 / 0,04. A soma dos stems fecha com a mix em -1,5 a -0,2 dB em 20-160 Hz.
Coerência linear baixa NÃO exclui vazamento não linear do bumbo (o separador pode atribuir sub do
bumbo ao baixo); no sub, o stem de baixo fica 6 dB (Slipknot) a 8 dB (Gojira) abaixo do de
bateria. Mesmo que 90% do sub do baixo separado fosse bumbo (-10 dB), ainda ficaria em ~-19 dB,
perto do nosso: então só dá para dizer que o nosso sub está no máximo igual, provavelmente bem
abaixo, das referências.
Não verificado: escuta; trecho de 60 s de cada música vs 55 s da nossa; afinação/arranjo
diferentes entre as músicas; stem de baixo com modelo especialista (não rodado); LUFS de
guitarra nossa inclui o que o dono chamou de guitarras (não o 'other' separado).
