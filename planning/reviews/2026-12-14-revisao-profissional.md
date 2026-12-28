# Revisão profissional do Sonora — 2026-12-14

Pergunta do dono: o Sonora, como está hoje, atende um engenheiro de gravação/mixagem
acostumado a Pro Tools / Logic fazendo trabalho pago? E o que fazer com o "Finisher tips"?

## O que foi revisado (leia antes)

- **O `main` local está 240 commits atrás do `origin/main`.** O checkout está em
  `5eeed1fb0` (2026-12-01); o produto de hoje é `origin/main` = `85542916c` (2026-12-13).
  Revisei o de hoje: código lido de um export de `origin/main` (fora do repositório) e
  telas capturadas do pacote instalado `sonora 0.0.1+20261213125213.gf1b0e6e77`, que está
  2 commits atrás de `origin/main` (os dois são site e BACKLOG, sem código de produto).
  Números de linha abaixo são de `origin/main`.
- Nenhum build foi feito. Nada foi alterado, commitado ou trocado de branch.
- Telas: 37 cenas no engine falso (`sonora-ui --demo --fake-engine --scene ...`) e 12
  faceplates num engine real particular (`--backend fake`, socket e sessões em diretório
  temporário, sem JACK), em 1920x1080. Capturas em
  `/tmp/claude-1000/s/750174306856/scratchpad/shots` e
  `/tmp/claude-1000/s/750174306856/scratchpad/real` (temporário; some no reboot).
- O engine do dono que estava rodando (PID 699832, JACK) não foi tocado.

## Veredito

**Ainda não é profissional — mas não por falta de produto.** A interface, o caminho de
gravação e os estados de erro estão no nível de um DAW sério. O que falta é prova: nada
foi medido em interface de áudio real, ninguém ouviu os processadores, e a suíte completa
não fica verde no `main` há pelo menos 30 noites. Um engenheiro não aceita trabalho pago
num sistema cujo "não perde take" é verdade em teste e desconhecido no mundo real. O
segundo problema é foco: há ferramentas de "mix automática" demais, espalhadas, e partes
de Logic visíveis sem o MIDI que as sustenta.

## Finisher tips: mover para dentro do editor do Finisher

**Recomendação única: mover.** Tirar a pílula flutuante da janela principal e mostrar as
dicas como uma seção "Tips" dentro do painel de insert do AS Finisher e do AS Track
Finisher (`ui/qt/qml/InsertPanel.qml`), logo abaixo do faceplate e acima dos gráficos. No
Finisher do Master, as dicas da mix; no de uma pista, só as daquela pista.

Por quê (visto na tela e no código):

- Hoje ela fica **no canto inferior esquerdo**, em cima do painel Groups, longe do editor
  a que pertence (captura `real/mix-face-real-finisher.png`: "Finisher tips 1";
  `Main.qml:1452-1458`). O manual diz "bottom-right" (`docs/user/finisher.md:32`). Ninguém
  decidiu o lugar: a própria nota de projeto deixa isso em aberto
  (`brain/research/native-finisher.md:98`).
- Ela aparece sozinha nas janelas Edit e Mix sempre que qualquer Finisher está na sessão,
  sem menu, sem preferência para desligar. É a única peça da interface que surge sem ser
  chamada.
- O que ela diz: até 6 frases do tipo "X embola em 180–450 Hz: corte ~N dB", "a mix pende
  para a esquerda", "o Finisher está no limite em N % das bandas" (22 regras em
  `plugins/analyze/data/finisher_tips.json`), com botão Show que abre o plug-in da pista.
  Nunca altera a mix.
- Um profissional não agiria sobre isso: os alvos vêm de perfis que o próprio manual chama
  de "judgements (low confidence)" e "starting shapes, not measurements", e "nobody has
  listened yet" (`docs/user/finisher.md:172-183`). Para ele a dica útil é uma só: "o
  Finisher está no limite / longe do perfil", que é informação **do plug-in**, e é lá que
  deve aparecer.
- Sobrepõe Mix Balance, Mix Assistant e Master Assistant, que já dizem o que corrigir.

O que a mudança toca: `Main.qml:1452-1458` (sai a instância), `FinisherTipsPanel.qml`
(vira seção; some a pílula e o estado dobrado), `InsertPanel.qml` (hospeda a seção quando
o plug-in publica os dados, mesmo teste de `finisher_tips_capable`),
`finisher_tips_controller.*` (filtra pelo insert aberto; `expanded` sai),
`ui/qt/tests/test_finisher_tips_panel.cpp` (reescrever), `docs/user/finisher.md` e
`.pt.md` passo 5, e o help do Track Finisher. O motor de regras em `plugins/analyze` fica
como está.

O que se perde: o aviso visível com o editor fechado. Se fizer falta, um contador pequeno
no próprio slot do insert resolve sem ocupar a janela.

Por que não remover: o Track Finisher se apresenta como "feeding the Finisher tips from
each track" (`docs/plugins/help/finisher_track.json:12`) e o Finisher promete que "o que
passa do teto vira dica". Remover (cerca de 1.300 linhas de código e dados, mais 900 de
teste) deixaria os dois sem essa saída. Remover só faz sentido junto com a decisão do
item 6 abaixo sobre o próprio Finisher.

## Achados

### Bloqueia uso profissional

**1. Nada foi validado em hardware real nem por escuta.** *(verificado nos registros)*
`planning/progress.json` em `origin/main`: `drivers.umc1820.channels` "Blocked: no
interface has been attached"; `drivers.umc1820.latency`, `.ipc`, `.exit` "Blocked on
hardware"; `system.hardening.soak` (24 h) e `system.hardening.crash_recovery` (queda de
energia) em andamento; `ui.comping.exit_test` em andamento. O painel mostra "Complete DAW
91 %" com esses critérios de saída abertos. Manuais: "Not judged by ear ... nobody has
listened yet" (`docs/user/finisher.md:172`), Tone Match "not yet checked by ear".
Havia um engine do dono rodando em JACK, então existe uso informal; não achei medição
registrada dele.
*Correção:* um roteiro de sessão real, registrado em `brain/research/`: 8 canais por 10
minutos no menor quantum estável, 2 horas contínuas, `kill -9` e queda de energia no meio
do take, abrir os arquivos em outro DAW; depois uma passada de escuta de cada AS em
material real. O download "preview" do site deveria depender disso.

**2. A suíte completa não passa no `main`: 30 de 30 nightlies falharam.** *(verificado,
`gh run list --workflow nightly.yml`)* No de 2026-12-13 (`85542916c`): falharam "Records
audio against PipeWire", "Plugin host against real LV2 and VST3 plugins", "Thread
sanitizer (rest)", "Portable modules under MSVC", "Sonora Setup for Windows", "USB
writer"; foram **cancelados** "Engine build and tests", "Qt interface build and headless
tests", os dois ASan e "RealtimeSanitizer (rest)". O gate de PR é só o micro build, então
hoje ninguém sabe se o produto inteiro passa nos próprios testes. Os `.deb` saem desse
`main`. Não diagnostiquei as causas (o job de PipeWire imprime `checks_failed=0` e sai
com 1).
*Correção:* parar features até o nightly ficar verde; cada job vermelho vira tarefa com
dono; release só de um SHA com nightly verde.

### Prejudica

**3. Mudanças de mix não têm undo, e há agentes que fazem até 256 de uma vez.**
*(verificado)* Faders, pan, mute, solo, sends, parâmetros e bypass de plug-in ficam fora
do Undo (`common/model/include/sonora/model/model.h:1040,1073,1083`). Para o fader isso é
igual ao Pro Tools. O problema é o Mix Agent: "Mix changes cannot be undone"
(`docs/user/mix-agent.md:16-19,76-78`). O Mix Assistant restaura parte, só enquanto a
sessão está na revisão do Apply (`docs/user/mix-assistant.md:69-71`).
*Correção:* snapshot automático da mix antes de qualquer job de assistente ou agente, com
"Restore mix" de um clique, válido até o fim da sessão.

**4. Ferramentas de mix automática demais, espalhadas.** *(verificado nos menus e telas)*
Mix Assistant, Mix Agent e AS Loudness no menu Setup; "Mix Balance…" na barra do Mix;
"Sync Tracks…" no menu Edit; Master Assistant, Vocal Glue, Tone Match em janelas
próprias; Finisher, Track Finisher, AS Mastering, AS Vocal Balance como plug-ins; a
pílula de dicas no canto. Várias respondem à mesma pergunta ("o que há de errado na
mix?").
*Correção:* um único menu "Assist" com todas; escolher entre Mix Balance e Mix Assistant
como a que diagnostica; o resto vira etapa dela ou sai do menu principal.

**5. Partes de Logic visíveis sem o MIDI que as sustenta.** *(menus verificados; som não
testado)* MIDI está fora da v1 por decisão do dono (2026-11-04) e gravação, playback,
instrumentos e piano roll estão `todo`. Mesmo assim o menu Edit oferece "Step
Sequencer" e "Loops", e existem Live Loops, Event List e Smart Controls (capturas
`shots/step-sequencer.png`, `shots/live-loops.png`). O próprio Step Sequencer admite que
uma lane sem destino "will not sound" (`ui/qt/qml/StepSequencer.qml:7-8`).
*Correção:* esconder atrás de uma preferência "experimental" até existir instrumento.

**6. O Finisher em si não está pronto para um profissional.** *(manual verificado;
julgamento meu)* O manual manda colocá-lo "after the limiter" no Master
(`docs/user/finisher.md:20`): EQ adaptativo, compressor e largura depois do limitador
final é o contrário da prática de masterização. Os perfis são de baixa confiança e
ninguém ouviu.
*Correção:* marcar como experimental até a escuta; rever a posição na cadeia (antes do
limitador, deixando só o teto true-peak por último).

**7. Sem saída de sessão para outro DAW.** *(verificado)* Export AAF fora de escopo
(dono, 2026-11-13); import AAF e `.ptx` em andamento; OMF não lido. Entrega para outro
estúdio é só por stems/bounce, que existem e parecem completos (`shots/bounce.png`).
*Correção:* aceitar e dizer isso no manual, com um "Export para outro DAW" que consolida
cada pista desde o zero em BWF com timestamp.

**8. Variantes mono mostram controles que só existem em estéreo.** *(visto)* AS-2A (mono)
com chave STEREO/DUAL; AS Limiter (mono) com CHANNELS DUAL/LINK; AS Finisher (mono) com
WIDTH, AMBIENCE e BALANCE; AS Track Finisher (mono) com gráfico "Applied to the Side".
*Correção:* o catálogo marca o que é só estéreo e o faceplate esconde ou apaga.

**9. Engine fora do ar: a barra superior fica ilegível.** *(visto, `shots/edit-no-engine.png`)*
O aviso vermelho "...not responding: meters show no data" é desenhado por cima dos
contadores S/E/L. É o pior momento para texto embolado.
*Correção:* os contadores somem ou encolhem quando há alarme; caso no teste
`ui_compact_toolbar`.

**10. AS Mastering sem nenhum medidor.** *(visto, `real/mix-face-real-mastering.png`)*
Compressor e limitador de master sem redução de ganho, sem loudness, sem curva; o painel
abaixo do faceplate fica vazio, enquanto AS Limiter e AS-2A têm curva e histórico.
*Correção:* publicar GR e curva como os outros.

### Acabamento

- **Nomes inconsistentes.** "AS-2A", "AS-1176", "AS-436" com hífen; "AS EQ", "AS Bus
  Compressor", "AS Limiter" com espaço. A regra do dono cita "AS-EQ", "AS-BUS COMPRESSOR"
  e o exemplo "AS-1175"; o que está no produto e no site é **AS-1176**, o número exato do
  original, e `.claude/rules/design-faceplates.md` ainda diz "no model number". Não achei
  marca de fabricante em QML, help ou manuais. O dono confirma 1176 ou 1175 e a regra é
  ajustada.
- Rótulo "no signal data" em cima de uma curva desenhada, e título do gráfico sobre a
  curva (Finisher e Track Finisher). Valores sentinela crus: "-120.0 dB" nos medidores do
  AS-1176, "-200.0 LUFS" no Mix Assistant (este no engine falso).
- As dicas seguem o idioma do sistema (`finisher_tips_controller.cpp:203`); o resto da
  interface é inglês. Numa máquina pt-BR a tela fica em duas línguas (não visto, lido).
- Botão "Open" na barra ao lado de File, que já tem "Open…". Não há menu Help; os manuais
  de `docs/user` não são alcançáveis de dentro do programa (só o "?" dos plug-ins).
- New Session mostra a pasta mas não deixa escolher (`NewSessionDialog.qml:125-133`); fica
  em Preferences. Preferences mostra o caminho cru do arquivo de configuração. I/O Setup
  corta o erro: "not connected: the interfa…".
- O mesmo erro aparece em três lugares ao mesmo tempo: rodapé, toast e central.

## O que está bom (verificado)

- Edit e Mix: densos, legíveis, consistentes; modos Shuffle/Slip/Spot/Grid, réguas, fades,
  takes em gravação, faixa de delay por pista ("dly 192 · 4.0 ms") à vista.
- Estados de erro que explicam e não somem: takes recuperados com Place on Timeline,
  plug-in recusado/bloqueado com motivo, taxa de amostragem recusada com a razão.
- Caminho de gravação, lido no código: checkpoint com `fdatasync` do cabeçalho e do áudio
  juntos (`common/audiofile/src/wav_writer.cpp:337-365`), conversão para RF64 em vez de
  estourar 4 GB, limites de take em banda, o save espera o checkpoint do disco
  (`engine/control/include/sonora/session_saver.h:14-22`), testes de `kill -9` e de PDC
  existem. O engine recusou subir com o diretório do socket em 0775 (visto ao vivo).
- Bounce offline roda os inserts em hosts próprios (`engine/control/include/sonora/bounce.h:9`).
- 11 de 12 faceplates pedidos carregaram como LV2 reais, com parâmetro movido e medidores
  com dados (o `tonaltrim` não é instalado como bundle).

## Não verificado

- Som de qualquer processador. Nenhuma escuta.
- Gravação e reprodução reais: não gravei; o engine particular usou o backend falso.
- JACK/PipeWire, interface USB, xruns, latência medida, sessão longa.
- A lista aberta das dicas do Finisher: vi só a pílula; a lista foi lida no QML.
- Qualquer interação de mouse e teclado; as cenas são estados montados.
- Se o Step Sequencer e o Live Loops produzem som.
- As causas dos nightlies vermelhos; Windows; ISO e boot.

## O que fazer primeiro

1. Nightly verde no `main`; nenhuma feature nova antes disso. Atualizar o `main` local.
2. Sessão real registrada (hardware, 2 h, `kill -9`, queda de energia) e escuta dos AS.
3. Snapshot e "Restore mix" antes de todo job de assistente ou agente.
4. Finisher tips para dentro do editor do Finisher; some a pílula.
5. Esconder Step Sequencer, Live Loops, Loops e Event List; um menu "Assist" só.
6. Controles estéreo nas variantes mono; barra com engine fora do ar; medidores do AS Mastering.
7. Decisão de nomes (AS-1176 ou AS-1175; hífen ou espaço) e ajuste da regra.
