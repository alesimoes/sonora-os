# AS De-Hum: spike R0 and first measured run

Spike (scratch harness, 48 kHz, 14 s, synthetic guitar-like signal plus hum
with a -30 dBFS fundamental, depth 40 dB, window 9 to 13 s). Question: can f0
be tracked tightly enough to lock harmonics to 8 kHz with a drifting mains?

| Case | Minimum reduction | f0 error |
|---|---|---|
| 60 Hz static, hum alone | 39.4 dB (n=133) | under 0.0001 Hz |
| 50 Hz static, hum alone | 39.3 dB (n=160) | under 0.0001 Hz |
| 60 Hz drifting 59.5 to 60.5 Hz at 0.1 Hz/s | 36.6 to 37.1 dB (spike) | about 0.006 Hz |
| 50 Hz drifting | 34.9 dB (spike) | about 0.006 Hz |
| plus guitar -40 dBFS peak, static 60 | 20.4 dB (note near a harmonic), 32 dB at n=133 | 0.001 Hz |
| plus guitar -18 dBFS, high harmonics | 12 to 15 dB | 0.001 Hz |

Answer: yes, the tracking is not the limit; the guitar's leakage into the
template is. No top cap. The suite's windows differ from the spike's (the
ramp ends at 10 s, window 5.5 to 9.5 s); the plugin suite reads 36 to 38 dB drifting after the loop was made robust to the job schedule (kick 0.04, settle after accept).

Plugin suite (`sonora-dsp-measure --processor dehum`, 48 kHz, depth 40 dB):
static hum 39.4/39.3 dB minimum; drifting 38.0/36.3; under a guitar (-40
dBFS peak) 14.1 dB minimum at n=11, 32.6 dB above 4 kHz (60 Hz); notes
0.19/0.002/0.0002 dB; null with no hum exact. Notch: 22.2 dB at the 32nd
harmonic of 60 Hz. The figures and the machine are in ADR-0370 and the PR.
