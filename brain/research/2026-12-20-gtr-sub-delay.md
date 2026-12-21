# Atraso do caminho Gtr Sub (sessao bounce 11 e versao 20:04)

Medido em 2026-12-20, motor `sonora-engine --backend fake` descartavel (sessao scratch `_claude_render`, copias das sessoes; nada do oficial foi tocado). Stem = `mix.bounce source=tracks:3839` (Gtr Base Match), float32, janela musica 164-190 s (frames 214320+164*48000 a +190*48000), apos bounce de aquecimento. "Linear" = os 10 inserts do Main em bypass; o caminho Gtr Sub e isolado como (stem com envio) - (stem sem o envio), exato em linear. Scripts em scratchpad `gsd/` (run.py, an.py).

## 1. A sessao 11 tem o atraso? Sim (medido)

Correlacao cruzada entre o resto do stem (sem Gtr Sub) e o caminho Gtr Sub, por banda (passa-banda de fase zero), lag do pico de |corr| (amostras a 48 kHz; + = Gtr Sub atrasado):

| banda | b11 lag / corr no pico / corr em lag 0 | 20:04 (NOVA) lag / pico / lag 0 |
|---|---|---|
| 60-150 | +75 / 0,73 / +0,39 | +84 / 0,67 / +0,25 |
| 150-400 | +65 / 0,68 / -0,44 | +67 / 0,71 / -0,49 |
| 400-800 | +49 / 0,74 / -0,54 | +10 / -0,77 / -0,53 |
| 800-2000 | +49 / 0,55 / +0,18 | +49 / 0,52 / +0,16 |

Mesmo comportamento da medicao anterior (66-76 amostras, -0,46/-0,56). O atraso NAO e da edicao de 19:55: ja existe na sessao 11. Contra o caminho seco (todos os envios removidos, corr com o resto 0,99): 150-400 lag +61 / -0,34 em lag 0.

Efeito (stem, linear): Gtr Sub soma +7,1 dB em 125 Hz, +4,1 em 160, 0 a +0,6 em 200-250, e -2,2 em 315, -2,2 em 400, -1,3 em 500 (20:04: -2,7/-2,3 em 315/400). Na mix inteira, Main ativo: +1,35 (125), +1,05 (160), +0,25 (200), -0,31 (250), -1,13 (315), -0,99 (400), -0,59 (500) dB; na 20:04: -1,01 (315), -0,79 (400). Perda mono do stem base (1/3 oitava 159/200/252/317 Hz): com Gtr Sub -4,5/-3,7/-7,3/-4,5 dB, sem -2,0/-0,9/-1,9/-1,7; da mix: -1,5/-1,5/-1,1/-1,6 contra -0,7/-0,5/-0,5/-0,9.

## 2. Causa (medido)

- Nenhum plugin do bus declara latencia: Saturator esta em quality "off" (default, sem latencia, saturator.cpp/h), AS EQ em modo "zero latency" (default), Compressor sem look-ahead, Bass Mono latencia 0 (plugins/native/*/include). O PDC do motor (engine/core/include/sonora/playback_plan.h, ADR-0012 7.3) so compensa latencia declarada; aqui nao ha. Nao e PDC.
- Bypass um por um do Gtr Sub (caminho vs resto, b11): slot 0 Saturator: sem mudanca (78/66/50/49). Slot 3 AS EQ (bells 364 e 589 Hz): 150-400 continua +72/-0,50, 400-800 vira -0,79 em lag 8. Slot 6 Compressor: sem mudanca (identico). Slot 7 Bass Mono: pico sobe para 0,94/0,89 mas lag igual (80/77): a rotacao de fase do cruzamento nao e o atraso. **Slot 1 AS EQ (hpf 81 Hz 6 dB/oit, bell +8,3 dB 125 Hz, shelf grave +5,6 dB 94 Hz, notch -19 dB 527 Hz, bell -3,8 dB 162 Hz, shelf agudo -24 dB 1 kHz, lpf 1 kHz 48 dB/oit): bypass elimina o atraso** (lags +3/-16/-2/0; corr em lag 0 +0,75/+0,59/+0,77/+0,97).
- E atraso de grupo de um filtro de fase minima, nao atraso constante. Atraso de grupo do EQ#1 medido pela fase do espectro cruzado (caminho sem EQ#1 -> caminho com EQ#1, coerencia 1,0): 100 Hz 186 amostras, 160 Hz 85, 200 Hz 66, 250 Hz 65, 300 Hz 59, 350 Hz 49, 420 Hz 21, 500 Hz -4 (notch), 600 Hz 17, 700 Hz 43, 800 Hz 57. Como distinguir: constante = o mesmo lag em todas as bandas e fase linear; aqui o lag cai de 186 para 21 amostras entre 100 e 420 Hz e o pico de correlacao muda de sinal a partir de 400 Hz (notch 527 Hz inverte a fase), logo e fase de minimo-fase (hpf + bell + notch + lpf de 8a ordem), a mesma natureza do Bass Mono, so que o Bass Mono nao e o responsavel. O lpf em 1 kHz (minimo do parametro) deixa +50 amostras em 800-2000 Hz.
- Nao ha estagio multibanda, linear-phase ou sobreamostrado na cadeia (Saturator off).

## 3. Conserto

Medido na COPIA (b11, Main ativo, mix inteira menos mix sem Gtr Sub, 125/160/200/250/315/400/500 Hz):
- como esta: +1,35/+1,05/+0,25/-0,31/-1,13/-0,99/-0,59 dB; correlacao com o resto +0,39/-0,44/-0,54.
- EQ#1 lpf off + notch 527 off: alinha (lag 5/5/15; corr em 0 +0,73/+0,72/+0,36) mas o caminho vira conteudo medio forte: +2,0/+2,1/+3,7/+2,3/+4,4/+4,7/+2,6 dB na mix (pior: 4,7 dB a 400 Hz). Mesmo com o EQ#3 (bells +9/+10 dB) tambem em bypass: +2,1/+2,2/+3,7/+2,3/+3,9/+3,5/+2,0 dB. Perda mono do stem fica -1,1/-0,7/-2,0/-2,1 (melhora de 3-5 dB) mas o ganho no 300-400 Hz da mix e grande. Conclusao: corrigir so a fase NAO e o conserto; o caminho tem conteudo de 150-800 Hz que hoje se cancela parcialmente.
- O conserto minimo e tirar o conteudo de 150-800 Hz do bus (ele deve carregar so 20-150 Hz, onde o lag e +75 amostras = 27 graus em 100 Hz e a correlacao em lag 0 e +0,39..+0,73). INFERIDO, nao renderizado: baixar o fim de passa-baixas (o lpf do AS EQ nao desce de 1 kHz; usar um corte por bell/shelf grave de -12 a -24 dB a partir de 150-200 Hz ou outro plugin de low-pass), ou reduzir o nivel do envio. Efeito esperado em 300-420 Hz: de -1,0/-1,1 dB para ~0 dB na mix; perda mono extra de 2-5 dB tende a sumir (inferido).

## 4. Nao determinado
- Nenhuma renderizacao do conserto inferido (limite de tempo). Nao testei se o lag aparece em tempo real (so bounce offline). A "NOVA" (20:04) foi usada como a "versao das 19:55"; NOVA2 nao foi renderizada.
