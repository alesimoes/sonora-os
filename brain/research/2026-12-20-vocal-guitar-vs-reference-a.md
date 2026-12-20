# Voz, guitarras e meio da mix (bounce _11) contra a referencia A (2026-12-20)

Queixas do dono: (1) voz com reverb demais, "longe", sem aveludado; (2) guitarras "espetadas com poeira"; (3) meio da mix sujo, pior no celular. Nada foi ouvido: tudo abaixo e medicao ou inferencia, marcada. A sessao oficial foi so lida (copia em `/home/alexandre/Sessions/_claude_render`, motor descartavel `--backend fake`, socket 0700, aquecimento antes de medir).

## 0. Atualizacao: sessao editada pelo dono e salva as 19:55 (medida contra a congelada de 16:41)

Copia da salva comparada (JSON) com `Session File Backups/uofend-oficial_CONGELADA_2026-12-20_antes-do-finisher-v2.sonora`; ambas renderizadas offline (mesmo motor descartavel, aquecimento antes). Mix inteira da versao nova: `Bounced Files/new_full_song_float32.wav` na copia de trabalho. Janelas dos stems: 164-190 s (base, riffs, voz, bateria) e 108-132 s (base, solo, clean). Grafico: `/mnt/dados/gravacoes/uofend-oficial/espectro_guitarras_novo_vs_referencia.png`.

Mudancas encontradas (antigo -> novo): Gtr Base Match gain -15,3 -> -16,33 dB, envio Sala -15 -> -30 dB, novo AS EQ no slot 5 (lpf 4746 Hz, shelf agudo 7 kHz +8,5 dB, bell 4334 Hz -5,5 dB Q5,9, bell 181 Hz +6,45 dB Q18, hpf 43,8 Hz); Gtr Body (bus) EQ passou a ter bell 222 Hz +8,4 dB, bell2 +8,5 dB, bell3 -17 dB, bell4 -7,8 dB, low shelf +3,5, high shelf -6,2; Gtr Punch ganhou um AS EQ (hpf 69 Hz, lpf 3089 Hz, bell2 +5,2 dB); Gtr Presence: AS Reverb em bypass, EQ hpf 1600 -> 813 Hz, lpf 5200 -> 6254 Hz (slope 1 -> 5), bell 2554 -> 3942 Hz -5,3 dB, bell 3158 -> 3790 Hz -12,5 dB Q18 -> 8,4, bell4 +4,3 -> -3,8 dB, bell3 -2,5 -> +4,8 dB (1898 Hz); Guit Presenca bus EQ hpf 1600 -> 1294 Hz, lpf 4300 -> 3640 Hz; Gtr Sub bus AS Bass Mono 110 -> 80,4 Hz, width_low 15 -> 40; Voz: envio Sala -9,62 -> -12,77 dB, novo AS Transformer (drive 24, output +1,61); Voz3 ganho -0,35 -> +1,82 dB, envio Sala -3,77 -> -7,96 dB; Voz 4 ganho -18,1 -> -13,9 dB; toms T1/T2/T3 ganho -13,0/-12,8/-13,2 -> -8,1/-8,5/-8,7 dB; OVERS Utility width 55 -> 81 %, ganho -18,1 -> -19,7 dB. Nao mudou: faixas Guit RIF L/R, Guitar Solo, Guit Clean, Guit bus, Main, Sala, automacao (todas as lanes iguais).

Veredito (medido):

| Questao | Antes | Agora | Veredito |
|---|---|---|---|
| Poeira da guitarra base (6-16 kHz menos 1-3 kHz) | -33,2 dB | -45,0 dB (ref A stem: -32,7, sem HF util) | melhor, 11,8 dB menos |
| Base 4-8 kHz menos 1-3 kHz | -8,7 | -18,1 (ref A -13,9) | melhor; agora 4 dB mais escura que o stem de referencia |
| Base, picos finos >3 dB/oitava em 2-8 kHz | 46 | 23,5 (ref 0) | melhor, ainda acima da referencia |
| Riffs (6-16/1-3; 4-8/1-3; picos) | -15,3; -6,4; 141 | -15,4; -6,7; 140 | igual: a poeira que sobra esta nos riffs, 7 dB mais brilhantes que a referencia em 4-8 kHz e 5,4 dB em 4-5 kHz |
| Solo e clean (6-16/1-3) | -37,4 / -29,9 | -37,7 / -30,2 | igual |
| Meio 160-800 Hz, mix inteira (re 100-16k) | -15,1 dB por banda | -15,1 (ref A -15,4, ref B -15,3) | igual; a mix ja bate com as duas referencias na media de 160-800 |
| Meio 160-800 Hz, base / riffs | -3,8 / -4,9 | -3,7 / -4,9 | igual |
| Perda mono da base em 159/200/252/317 Hz (janela 164-190) | -5,1/-4,0/-7,3/-4,4 | -6,6/-5,8/-6,2/-3,7 | igual a pior (1,5 dB pior em 159-200); Bass Mono do Gtr Sub foi para 80 Hz (mais baixo) |
| Mix inteira: LUFS / LRA / pico verdadeiro (float) | -9,5 / 3,8 / -1,8 | -9,7 / 3,8 / -2,1 | quase igual; ref A -10,4 / 4,3 / +0,3, ref B -6,7 / 4,1 / +0,6 |
| Mix inteira 2,5-5 kHz | -16,8 | -18,1 (ref A -16,6, ref B -18,1) | mexeu: -1,3 dB, agora igual a B e 1,5 dB abaixo de A; maximo -2,3 dB em 4 kHz |
| Voz (stem 164-190 s, LUFS) | -12,0 | -11,6 | +0,4 LU (efeito liquido de ganho Voz3 +2,2 dB, envio Sala menor, AS Transformer) |
| Bateria (stem LUFS) | -14,6 | -14,8 | igual (-0,2 LU; toms +5 dB de fader mas gateados) |

Proximos 3 movimentos (todos inferidos a partir das medidas): (1) riffs, onde ficou a poeira: Guit RIF L/R AS EQ#1 lpf 5824 -> 4500 Hz e trocar os tres entalhes Q18 da Guit bus EQ#2 por um bell largo (-3 dB, 3,7 kHz). (2) devolver 2 a 3 dB na base em 3,5-4,5 kHz (agora abaixo da referencia): Gtr Base Match AS EQ slot 5, bell4 4334 Hz -5,5 -> -3 dB e lpf 4746 -> 5500 Hz. (3) mono: Gtr Sub bus AS Bass Mono 80 -> 350 Hz (a perda mono de 4-7 dB em 159-317 Hz nao melhorou) e tirar os bells +9,3 dB (364 Hz) e +10,6 dB (589 Hz) da EQ#3 do Gtr Sub.

## 1. Metodo e limites

- Stems por `mix.bounce offline float32 source=tracks:<ids>` (voz = 8 faixas de voz com Voz Smash e Sala; guitarras = Gtr Base Match + Guit RIF L/R). Janela principal 164-190 s de tempo musico (voz cantada + riffs + bateria); a cancao inteira (0-208 s) so para voz e guitarra com Main ativo. Sessoes: `main` (como salva), `nomain` (Main bypass; linear: a soma dos stems voz+guitarra+baixo+bateria+teclado reproduz a mix a 0,1 dB, medido), variantes de voz (sem envio Sala, sem Voz Smash, sem AS Echo, tudo seco) e de guitarra base (sem cada caminho Gtr Sub/Body/Punch/Presence, sem nenhum).
- Referencia A: `/home/alexandre/sep2-work/base_{vocals,guitar,drums,bass}_*_60-120.wav` e a mix de 60-120 s. **Limites da separacao (medidos):** o stem de guitarra da referencia quase nao tem energia acima de 5 kHz (5-8 kHz a -31 dB, 8-12 kHz a -48 dB re total), entao fizz/poeira acima de 5 kHz NAO pode ser comparado com ele; o stem de voz tem bleed, e so 2 fins de frase foram detectados (cauda da referencia = fraca). `other` esta vazio.
- Metricas: Welch 8192, media dos blocos ativos (10 % mais altos menos 15/20 dB), bandas 1/6 de oitava normalizadas em 100 Hz-16 kHz; cauda = queda do envelope de 10 ms apos fim de frase; "espigas" = excesso do espectro fino sobre a mediana local de 1/3 de oitava; perda mono = potencia de (L+R)/2 contra media L/R (descorrelacionado = -3 dB; abaixo de -3 = anti-fase parcial).

## 2. Voz

Medido (janela 164-190, Main ativo; referencia = stem separado 60-120 s):

| Metrica | Nossa | Ref. A |
|---|---|---|
| 150-400 Hz re total | -9,2 dB | -8,3 |
| 400-1k | -5,4 | -3,7 |
| 2,5-5k | -8,0 | -13,8 |
| 5-8k | -13,5 | -19,4 |
| 8-12k | -17,3 | -21,6 |
| calor (150-400) menos presenca (2-5k) | -3,9 dB | +2,4 dB |
| 2,5-5k menos 1-2,5k | -3,4 | -9,4 |
| rugosidade espectral 2-8k (desvio, dB) | 3,7 | 1,3 |
| picos >3 dB por oitava, 2-8k | 71 | 9 |
| correlacao L/R | 0,94 | 0,93 |
| crest400 | 12,2 | 11,6 |

- Medido: a voz e mais clara que a referencia em 2,5-10 kHz (+4 a +8 dB em 4-8 kHz) e tem menos corpo em 400 Hz-1 kHz; o desequilibrio calor/presenca e de cerca de 6 dB. Isto bate com "sem aveludado". A comparacao acima de 8 kHz sofre do corte do separador (inferido).
- Medido: o espectro da voz e recortado por entalhes estreitos (AS EQ da faixa Voz: -20,5 dB em 2224 Hz Q18, -21,4 dB em 4405 Hz Q18, -13,8 dB em 7046 Hz Q18; segundo EQ: -15,8 dB em 6747 Hz Q17; Vozes bus: -9 dB 520 Hz, -8,5 dB 1008 Hz, ambos Q4). A rugosidade 3x maior que a da referencia e medida; que ela seja o que o dono ouve como "nao aveludado" e inferencia.
- Nivel: stem de voz -2,6 LU re mix (LUFS stem Main ativo -12,0 contra mix -9,4) e guitarras -2,7 LU: voz e guitarra estao no mesmo nivel (+0,1 LU); na referencia separada a voz esta 1,5 LU abaixo da guitarra (-7,0 e -5,5 LU re mix). Nao ha evidencia de voz baixa em nivel (medido; stems com separacao nao sao exatamente comparaveis). Em linear: voz -2,6, guitarras -3,5 LU.
- Reverb/eco (variantes, janela 164-190, fim de frase; queda do envelope a 400 ms apos o fim da frase): tudo ligado -22,5 dB; sem envio Sala -23,1; sem Voz Smash -23,0; sem AS Echo -29,3; tudo seco -59. LUFS do stem: tudo -12,0; sem Sala -12,3 (caminho Sala cerca de -12 dB re stem); sem Voz Smash -15,5 (o Smash e 3,5 LU); sem Echo -11,7; seco -15,8. Cada um dos tres (Sala, Echo, cauda do Smash) sustenta sozinho a cauda de -23 dB a 400 ms; so remover o Echo baixa de forma clara. A referencia mostra -25,0 dB a 400 ms (n=2, fraco). Conclusao: a cauda da voz e semelhante a da referencia (medido, fraco); a sensacao de "reverb demais" vem da soma de tres fontes pequenas, nao de uma so (inferido). Valores atuais: Sala (AS Reverb) decay 1,2 s, predelay 22 ms, high_cut 7,5 kHz, low_cut 220 Hz; envio Voz->Sala -9,6 dB, Vozes bus->Sala -15 dB; AS Echo da Voz mix 7,2 % (hpf 155, lpf 2,2 kHz), da Voz3 mix 11,5 % (lpf 7,2 kHz); Voz Smash: compressor 8:1, limiar -34 dB, makeup +8 dB, bus -8 dB (makeup alto levanta caudas).
- Telefone (ver sec. 5): a voz e o stem mais forte (-4,6 dB re mix com filtro de telefone, 39 % da potencia em 400-800 Hz), portanto no celular ela nao esta "atras" em nivel.

## 3. Guitarras

- Medido: janela 164-190, stem guitarras: 60-150 -5,7 dB, 150-400 -5,2, 400-1k -8,8, 1-2,5k -6,3, 2,5-5k -7,8, 5-8k -20,1, 8-12k -48,5, 12-16k -63 (re total 100-16k). Nao ha energia acima de 8 kHz nas guitarras da nossa mix: o fizz acima de 8 kHz nao vem das guitarras. Fizz 6-16k menos 1-3k: -23,1 dB nossa (base -33,2, riffs -15,3).
- Medido: o riff termina num plato em 5-7 kHz (-22 dB em 5 e 6,3 kHz) e cai 34 dB ate 8 kHz (-56): lpf em 5,8 kHz (Guit RIF L/R EQ#1) + shelf -10 dB + lpf 9,35 kHz da Guit bus. A referencia nao tem como ser comparada ai (limite da separacao).
- Medido: espigas finas 2-8 kHz: referencia 0 picos >3 dB/oitava, desvio 0,9; nossa 52 picos, desvio 2,3 (base 42, desvio 2,2; riffs 142, desvio 4,0, picos de +15 dB em 2080 Hz, +13 em 2350, +9 em 2605, +9,5 em 2740, buracos a -8 dB em 2941, 5162, 7760 Hz). Os picos do riff estao a ~255-270 Hz entre si: parecem linhas harmonicas da nota do riff (inferido); os buracos e vizinhos de entalhes Q18 da Guit bus EQ#2 (-9,3 dB 2228, -5,9 dB 3686, -7,5 dB 5136 Hz) aumentam a aspereza relativa (inferido).
- Comparado a referencia (1/6 de oitava, total 100-16k): guitarras ficam +3,6 dB em 1 kHz, +4,3 dB em 1,6 kHz, +3,9 dB em 4 kHz, +5,9 dB em 400 Hz; abaixo de 315 Hz -2 a +2 dB (medido). Acima de 5 kHz sem referencia valida.
- Mix inteira contra mix da referencia (mesma normalizacao 100-16k, medido): 2,5-5k +0,8 dB, 5-8k +1,8, 8-12k +2,7, 60-150 -1,7; fizz 6-16k menos 1-3k -9,1 contra -10,5. Ou seja, a poeira, se for real, esta mais na soma de voz (5-12 kHz +5 dB) e bateria do que nas guitarras (inferido).
- Caminhos paralelos da guitarra base (Gtr Presence: Multiband + EQ lpf 5,2 kHz + AS Reverb mix 37 %, decay 1,36 s, predelay 33 ms): caminho a -18 a -23 dB re stem em 1-3 kHz, sem correlacao com o seco (medido); cauda de reverb nas medias (inferido como parte da "poeira").

## 4. Meio da mix (150-800 Hz), medido nos stems lineares

- Soma dos stems = mix em todas as bandas (diferenca <0,4 dB), logo a analise de interacao vale. Interacao de pares de papeis (voz, guitarras, baixo, bateria, teclado) em 100-3200 Hz: |dB| <= 0,4 (so voz+teclado a +0,4 em 252 Hz; guitarra+baixo +0,3 em 159 Hz no mono): NAO ha cancelamento nem reforco entre papeis diferentes.
- Quem carrega 150-400 Hz (potencia, vista de telefone; mix linear): bateria 40 % (caixa 30 %, overheads 9 %, bumbo 3 %), guitarras 25 %, voz 16 %, teclado 16 %, baixo 2 %. 400-800 Hz: voz 39 %, bateria 26 % (caixa 26 %), guitarras 17 %, teclado 16 %, baixo 1 %. Em estereo cheio, 200-500 Hz: guitarras -3 dB re mix, bateria -5, teclado -8 a -10, voz -6 a -18, baixo -17 a -23.
- Caixa: CX.Tratada AS EQ#0 bell 200 Hz +6 dB; Caixa Punch (bus) EQ bell 200 Hz +8,9 dB e low shelf +7,4 dB; CX.dup2 bell 317 Hz +11,8 dB (Q default) e bell 3,15 kHz +6,7 dB. (Parametros lidos; peso de cada um na caixa nao isolado.)
- Gtr Sub bus: caminho isolado (linear, exato = com menos sem), relativo ao stem da guitarra base: -2,6 a -4,1 dB em 160-317 Hz, -6 dB em 400 Hz; correlacao com o resto -0,46 em 150-400 Hz e -0,56 em 400-800 Hz (lag zero), com pico +0,63 a 67 amostras (1,4 ms) de atraso: parte do caminho esta atrasada e em oposicao. Efeito na mix: +2,2 dB em 150 Hz, +1,6 em 168, 0 a +0,8 em 190-240, mas -1,0 a -1,4 dB em 300-420 Hz e -0,5 em 476 Hz (medido). Bells da EQ#3 do bus: +9,3 dB em 364 Hz e +10,6 dB em 589 Hz; EQ#1: bell +8,3 dB em 125 Hz, shelf +5,6 dB em 94 Hz, notch -19 dB em 527 Hz.
- Perda mono (potencia mono contra media L/R, 1/3 de oitava; descorrelacionado = -3 dB): mix -2,2 dB (159 Hz), -1,9 (200), -1,3 (252), -2,1 (317), depois -0,4 a -1,0 dB; voz -0,1 a -0,4; baixo e teclado 0; bateria -0,2 a -0,6; guitarra base -5,0 / -4,2 / -7,4 / -4,5 dB em 159/200/252/317 Hz (so o caminho seco da base: -3,4 / -1,5 / -2,7 / -2,2); riffs -0,5 a -1 dB. Sem o caminho Gtr Sub, a base volta a -2,5 / -1,0 / -2,0 / -1,6 dB (medido): o Gtr Sub e o que da a perda mono extra de 2-5 dB entre 159 e 317 Hz. Sem Body ou sem Punch a perda sobe (-4 a -10 dB): eles ajudam.
- Main EQs (6 instancias de AS EQ; leitura de parametros, efeito nao medido separadamente por causa da nao linearidade do Main): bell Q4 em 170 Hz +2,6 dB, 252 Hz -2,3 dB, 440 Hz +2,6 dB, 504 Hz -3,5 dB, 635 Hz -1,2 dB, mais 3 kHz +3 dB e shelf 2,5 kHz +1,8 dB: a alternancia pico/vale (+2,6/-2,3/+2,6/-3,5) em 170-504 Hz tem a mesma forma de serra descrita pelo coordenador (inferido; nao e comb de fase, que teria espacamento linear, enquanto 226/285/359/453 Hz e logaritmico).
- Baixo bus AS EQ: bell +6 dB em 226 Hz (e +12 dB em 44 Hz) (parametros).

## 5. Simulacao de celular (stems lineares, janela 164-190)

Filtro: mono (L+R)/2, passa-altas 250 Hz 12 dB/oit, passa-baixas 7 kHz 12 dB/oit, +4 dB em 3 kHz. Medido:

- Nivel largo (RMS com filtro, re mix): voz -4,6 dB, bateria -5,4, guitarras -6,1, teclado -10,0, baixo -19,4, bumbo -18,8, caixa -6,0, overheads -14,0; em estereo cheio: voz -6,6, guitarras -5,0, baixo -11,1.
- Baixo: so 8,5 % da potencia do baixo esta acima de 150 Hz (150-800 Hz = -11,5 dB do total do baixo): no celular o baixo some (-19,4 dB). Os reforcos sub (Baixo Sub, Gtr Sub) custam headroom sem serem ouvidos (inferido pelo filtro; custo de headroom nao medido).
- Perda mono da mix de 1,3-2,2 dB em 159-317 Hz e quase toda da guitarra base via Gtr Sub (sec. 4).

## 6. Tabela de recomendacoes (poucos movimentos grandes)

Medido = a causa e o efeito foram medidos; inferido = causa ou efeito audivel supostos. Nada foi ouvido nem aplicado.

| # | Problema | Onde | Parametro | Atual | Sugerido | Base |
|---|---|---|---|---|---|---|
| 1 | Voz sem aveludado, clara demais (+5 dB em 4-8k, calor -6 dB) | bus Vozes, AS EQ#0 | high_shelf 3 kHz / bell4 4,2 kHz | +5,0 / +3,5 dB | +2,0 / +1,0 dB | medido (desequilibrio) / inferido (valor) |
| 2 | idem, corpo | bus Vozes, AS EQ#0 | bell1 520 Hz / bell2 1008 Hz / bell3 285 Hz | -9,0 / -8,5 / -3,5 dB | -4,5 / -4,0 / -1,5 dB | medido (400-1k -1,7 dB vs ref) / inferido |
| 3 | idem, aspereza por entalhes | faixa Voz, AS EQ#2 bells 3 e 4 e AS EQ#7 bell4 | gain/Q | -20,5 dB Q18 @2224, -21,4 dB Q18 @4405, -13,8 dB Q18 @7046, -15,8 dB Q17 @6747 | -6 dB, Q4-6 nas quatro | medido (rugosidade 3x) / inferido (causa) |
| 4 | Reverb/eco somados | Voz3 AS Echo mix; Voz AS Echo mix | mix | 11,5 % / 7,2 % | 5 % / 4 % | medido (Echo sustenta a cauda a 400 ms: -22,5 vs -29,3 dB) / inferido (valor) |
| 5 | idem | Vozes bus -> Sala | envio | -15 dB | -20 dB | medido (Sala = -0,3 LU) / inferido |
| 6 | idem, voz "longe" | Sala AS Reverb | predelay | 22 ms | 40 ms | inferido |
| 7 | Smash levanta caudas | Voz Smash AS Compressor | makeup / bus | +8 dB / -8 dB | +5 dB / -8 dB (mais 1 dB de compensacao na Vozes se a presenca cair) | medido (Smash = 3,5 LU, mesma cauda -23 dB) / inferido |
| 8 | Poeira nas guitarras (plato 5-7 kHz, espigas) | Guit RIF L/R AS EQ#1 | lpf / high_shelf | 5824 Hz / -10,4 dB | 4800 Hz / manter | medido (plato) / inferido (valor) |
| 9 | idem, entalhes estreitos | Guit bus AS EQ#2 | bells Q18 em 2228/3686/5136 | -9,3 / -5,9 / -7,5 dB | uma bell Q3 em 3,7 kHz -3 dB | medido (aspereza) / inferido (causa) |
| 10 | idem, cauda de reverb | Gtr Presence AS Reverb | mix | 37 % | 15 % | medido (caminho -18 dB) / inferido |
| 11 | Perda mono 2-5 dB em 160-320 Hz da base | Gtr Sub bus, AS Bass Mono | freq | 110 Hz | 350 Hz | medido (causa: Gtr Sub) / inferido (solucao) |
| 12 | Anti-fase 300-500 Hz do Gtr Sub e meio sujo | Gtr Sub EQ#3 | bell 364 Hz / 589 Hz | +9,3 / +10,6 dB | +3 / 0 dB | medido (mix perde 1,0-1,4 dB a 300-420 Hz com o caminho) / inferido |
| 13 | Serra no meio e acumulo 170-440 Hz | Main, AS EQ#4 bell2 / EQ#5 bell2 | 440 Hz / 170 Hz | +2,6 / +2,6 dB | 0 / +1 dB | inferido (de parametros) |
| 14 | Caixa carrega 30 % do 150-400 Hz no celular | Caixa Punch EQ bell 200 Hz; CX.Tratada EQ#0 bell 200 Hz | gain | +8,9 / +6,0 dB | +5 / +3 dB | medido (participacao) / inferido (valor) |
| 15 | Baixo inaudivel no celular | bus Baixo AS EQ | bell 226 Hz (ja +6 dB); acrescentar bell 500-700 Hz | n/a | harmonicos: +2 dB em 400-700 Hz (ou Baixo Grit +1,5 dB) | medido (8,5 % da potencia acima de 150 Hz) / inferido |

Voz: nao mexer no nivel da voz (medido +0,1 LU re guitarras, -4,6 dB re mix no celular).

## 7. Nao determinado

- Nada foi ouvido. A comparacao >5 kHz de guitarra e impossivel com o stem da referencia (separador corta). Cauda da referencia com n=2. Efeito isolado das 6 EQs do Main nao medido (nao linear). Atraso de 66-76 amostras entre o caminho do Gtr Sub e o seco: medido, causa (PDC ou inserts do bus) nao identificada. Janela unica de 26 s para os testes de variantes; nao ha repeticao.

## 8. Reproduzir (verificacao mono/celular de qualquer bounce)

`python3 phonecheck.py MIX.wav voz=voz.wav guit=guit.wav baixo=baixo.wav` (stems por `mix.bounce ... source=tracks:<ids>`), com numpy e ffmpeg:

```python
import subprocess,sys,numpy as np
R=48000
def load(p): return np.frombuffer(subprocess.run(['ffmpeg','-v','error','-i',p,'-ac','2','-ar',str(R),'-f','f32le','-'],capture_output=True,check=True).stdout,np.float32).reshape(-1,2).astype(np.float64)
def phone(m):
    F=np.fft.rfft(m); f=np.fft.rfftfreq(len(m),1/R)+1e-9
    h=1/np.sqrt(1+(250/f)**4)/np.sqrt(1+(f/7000)**4)*10**(4*np.exp(-0.5*(np.log2(f/3000)/0.6)**2)/20)
    return np.fft.irfft(F*h,len(m))
def bandp(x,lo,hi):
    f=np.fft.rfftfreq(len(x),1/R); P=abs(np.fft.rfft(x*np.hanning(len(x))))**2
    return 10*np.log10(P[(f>=lo)&(f<hi)].sum()+1e-20)
TH=[(c*2**(-1/6),c*2**(1/6)) for c in 160*2**(np.arange(13)/3)]
G=[(150,400),(400,800),(800,1600),(1600,3200),(3200,6400)]
files=[('MIX',sys.argv[1])]+[tuple(a.split('=',1)) for a in sys.argv[2:]]
X={n:load(p) for n,p in files}
for n,x in X.items():
    print(n,'mono loss dB/third-oct',[round(bandp(x.mean(1),lo,hi)-10*np.log10((10**(bandp(x[:,0],lo,hi)/10)+10**(bandp(x[:,1],lo,hi)/10))/2),1) for lo,hi in TH])
M={n:phone(x.mean(1)) for n,x in X.items()}
tot=10*np.log10(sum(10**(bandp(M['MIX'],lo,hi)/10) for lo,hi in G))
for n,m in M.items(): print(n,'phone bands re mix',[round(bandp(m,lo,hi)-tot,1) for lo,hi in G])
```

Em sessoes com Main ativo os stems nao somam (nao linear): para a soma e a interacao, fazer o bypass dos inserts do Main na copia.
