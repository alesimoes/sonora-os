# Usabilidade da edição (janela Edit, timeline, transporte, teclas) - 2026-12-27

Só estudo: nenhum código alterado, nenhum build.

**Base do código:** `integration/2026-12-27` (91e4056e0). Caminhos relativos a `ui/qt/src/`, salvo indicação.
**Teste ao vivo:** build instalado `0.0.1+20261224170130.g6482701d4` (24/12, mais antigo que a integração), num
display virtual próprio, sessão demo, engine FALSO, perfil Pro Tools, mouse e teclado injetados. Os arquivos
`edit_separate`, `edit_clipboard_ops`, `view_tool_gestures`, `edit_clip_gain` e `edit_track_selection` são idênticos
nos dois, então esses resultados valem para a integração.

Marcas: **[V]** visto ao vivo; **[C]** só lido no código, não executado; **[M]** comportamento do Pro Tools citado de
memória, não conferido no guia da Avid. Esforço: S = poucas linhas, M = um módulo, L = vários arquivos.
Áudio real, engine real, comping, elastic e Sync Tracks não foram exercitados ao vivo.

## Crítico: a edição atinge tracks diferentes das que a tela mostra

### 1. Tracks escolhidas com Ctrl-clique: cada comando edita um conjunto diferente [V]
Reproduzir: arraste um range no Kick; Ctrl-clique no nome do Hi-Hat (Snare no meio, não escolhido). Os dois nomes
acendem, mas o range só é desenhado no Kick (`timeline_scene.cpp:433` ignora `Selection::picked`).

| Comando | O que aconteceu |
|---|---|
| Cut, Nudge | editam Kick **e** Hi-Hat (o Hi-Hat sem nenhum destaque) |
| Delete, Duplicate, B (Separate) | editam **só o Kick**, sem aviso |
| Repeat, Insert Time, Delete Time, Strip Silence, Heal | mesmo laço, só a primeira track [C] |

Efeito: numa bateria, Delete Time ou Delete tiram uma track de sincronia com as outras, em silêncio.
Causa: `edit_range()` devolve `Span{count=1, tracks=[...]}` e estes laços usam `e.count`/`span()` em vez de
`span_tracks(e)`: `edit_separate.cpp:32,260,275,326,339`, `edit_clipboard_ops.cpp:348,376,398,414`,
`edit_strip_silence.cpp:32`. `range_targets.h` já proíbe isso no comentário.
Correção: todos passam por `selected_tracks()`; a cena desenha o range em todas; um teste por comando. **M**

### 2. Grupo "Edit" não liga edição nenhuma [V]
Reproduzir: Kick + Snare, Ctrl+G, tipo Edit/Mix, link Selection aceso, OK. Arraste um range no Kick e aperte Delete,
ou arraste o trecho: só o Kick muda.
`kGroupEdit` é gravado e mostrado, e nada o consulta; a ADR-0287 (linha 56) diz "stored, not yet honoured". O link
Selection só age no clique do nome (`edit_track_selection.cpp:74`), não na timeline (`edit_gestures.cpp:75`).
É o controle que mente mais caro para quem edita bateria multitrack.
Correção: press/drag na timeline estende a seleção aos membros; mover, trim e fade de clipe aplicam a todos num só undo.
**L** (depende do 1). Até lá, a janela deve dizer que Edit ainda não atua (**S**).

### 3. Vários clipes escolhidos: ganho muda só o último [V]
Shift-clique em dois clipes, Ctrl+Alt+Cima três vezes: os dois têm contorno, só o último ganhou +3 dB.
`edit_clip_gain.cpp:33,47` não testa `many_picked()`. Fades, Consolidate, Strip Silence e Separate também não testam [C].
Correção: aplicar a todos os escolhidos, ou recusar dizendo por quê. **M**

## Alto: ferramentas e teclas que não funcionam

### 4. Zoomer e Scrubber são botões sem função [V]
F5 e arrastar sobre a timeline: o ícone acende e o gesto seleciona um range. Clique não dá zoom. F9 e arrastar: só move o cursor.
`view_press/view_move/view_release` (`view_tool_gestures.cpp`) só são chamados pelos testes; `SessionModel::press`
(`session_model_gestures.cpp`) nunca os chama, e `set_auditioner` também não é ligado. O BACKLOG (linha 3337) marca como feito.
Defeito escondido que aparecerá ao ligar [C]: `zoom_rect` espera Y em linhas de track e recebe pixels
(`view_tool_gestures.cpp:66`), o que joga a vista para a primeira track.
Correção: ligar os três no `SessionModel`, converter Y, desenhar a caixa, testar pelo `SessionModel`. Zoomer **M**; áudio do Scrubber **L**
(sem áudio, esconder o botão, **S**).

### 5. Rewind, Fast Forward, Ir ao fim e Meia velocidade não existem [V, engine falso; C, engine real]
Keypad 1, keypad 2, Alt+Enter e Shift+Espaço respondem "not implemented in this build". O engine real também não
instala nenhum dos quatro. Já consta no BACKLOG (130, 217).
Correção: os três primeiros são locates (**M**). Ao fazer: só `return_to_zero` atualiza o ponto de inserção
(`key_router.cpp:276`); sem estender isso, o Play voltaria ao cursor antigo. Meia velocidade é **M/L**.

### 6. Shift-clique não estende a seleção [V]
Clique no meio de um clipe, Shift-clique adiante: o cursor só pula. Não há `Shift+Tab` nem `Shift+Enter` ("is not bound").
`press()` ignora `drag_shift_` no caso Range (`edit_gestures.cpp:128`). É gesto básico do Pro Tools [M].
Correção: Shift estende do ponto/range atual, também para outras tracks; mais os dois comandos de teclado. **S/M**

### 7. Arrastar até a borda não rola a timeline [V]
Com zoom, arrastar um range para fora da janela e segurar 2 s: a seleção para na borda. Vale para mover e trim [C]. Obriga a
reduzir o zoom para qualquer seleção longa. Correção: rolagem por timer durante o arrasto. **M**

### 8. Elastic Audio, warp e quantize não têm porta de entrada [C]
`WarpPanel.qml` e o painel de Groove só são criados pelas cenas de teste (`scenes/elastic.cpp`, `scenes/groove.cpp`).
Digitar `elastic ...` em Tempo… sempre recusa: "cannot reach the engine from tempo.edit yet" (`ui/elastic/src/elastic_command.cpp`).
Restam Trim em modo Stretch (razão única, um clipe) e Sync Tracks. `groove` e `detect` só por texto; a ajuda do diálogo não cita `groove`.
Correção: item "Warp…" no menu do clipe abrindo o painel que já existe. **M**

### 9. Botão direito no clipe só oferece "Edit pitch…" [V]
Num clipe de bumbo o menu tem uma única linha, cinza. Falta Cut, Copy, Clear, Separate, Fades, Clip Gain, Rename, Colour,
Group, Loop, Consolidate: todos já são comandos. Num espaço vazio, nada. Correção: `ClipContextMenu` com eles, pitch por último. **M**

### 10. Teclas do perfil que o Ubuntu/GNOME toma antes [C: `gsettings` desta máquina, não apertado no desktop]
O Sonora não pede inibição de atalhos ao compositor. Conflitos com os atalhos padrão lidos aqui:

| Tecla | No perfil | No GNOME |
|---|---|---|
| Ctrl+Alt+Cima/Baixo | ganho do clipe | troca de workspace |
| Ctrl+Alt+Shift+setas | mover track, slot anterior/próximo | move a janela de workspace |
| Ctrl+Alt+D | Automation Dip | mostra a área de trabalho |
| Ctrl+Alt+T | Thin Automation | abre o terminal |
| Super+1..6 | alturas de track | abre app do dock |

Correção: inibir atalhos em Wayland com a janela em foco (**M**) ou trocar as teclas `origin: sonora` (**S**).

## Médio

| # | Problema | Correção | Esf. |
|---|---|---|---|
| 11 | **Smart Tool sem retorno visual.** O cursor é sempre a seta (`EditWindow.qml:342`, sem `hoverEnabled`): não se sabe se o clique vai cortar, mover, fazer fade ou selecionar [C] | cursor por zona via `hit()` | M |
| 12 | **Marcador não arrasta nem renomeia.** Arrastar a bandeira a deixa no lugar e leva o cursor para onde soltou [V]. `MoveMarker` já existe; renomear não tem operação (BACKLOG 814) | arrastar S; renomear M (contrato) | S/M |
| 13 | **Faltam no catálogo:** Mute Clip (Ctrl+M), Trim to Selection (Ctrl+T), snap fora do modo Grid (Shift+F4), Insert Silence, zoom presets 1-5. Ctrl+M e Ctrl+T dizem "is not bound" [V]. O modelo já tem `Region::mute` e a tela já o desenha | começar por mute e trim | M |
| 14 | **Keypad 5 e 6 sem função** [V]; no Pro Tools são Loop Record e QuickPunch [M]. Os comandos existem em Alt+L e Ctrl+Shift+P | conferir no guia e ligar | S |
| 15 | **Ctrl+Alt+G abre Clip Gain**, mas no Pro Tools é Group Clips; o próprio comentário do perfil admite. Group ficou em Ctrl+Alt+J | trocar as duas | S |
| 16 | **Group Clips** só com range e numa track; clipes escolhidos com Shift não servem (`edit_clip_groups.cpp:45`) [C] | aceitar os escolhidos; várias tracks é L | S/L |
| 17 | **Ctrl+F com clipe inteiro selecionado recusa** [V]; no Pro Tools abre fades em lote [M]. A mesma recusa aparece em dois avisos | fade in + out com o diálogo; um aviso só | M |
| 18 | **Nudge só com o cursor recusa** ("select a region to nudge") [V]; no Pro Tools move o cursor [M] | mover o ponto de inserção | S |
| 19 | **Cut não leva automação e não avisa** em Slip; Clear apaga a automação do trecho com Automation Follows Edit. Paste, Duplicate e Repeat também não carregam (`edit_clipboard_ops.cpp`) [C] | carregar ou, no mínimo, avisar | M (aviso S) |

## Baixo

- Setas, Home, Page Up/Down sem função [V]. Pro Tools marca in/out com as setas durante o play [M]. **S/M**
- Menus mostram "Cmd+Backslash" num teclado que tem Super [V]. **S**
- Grid para em 1/16, sem tercina, 1/32, grid em tempo ou por clipe (`time_format.h:112`) [C]. **M**
- Undo de tempo é separado de Ctrl+Z, só no submenu Tempo and Key [C]; é decisão de ADR, mas confunde. **S** (dica no diálogo)
- `keymaps/README.md` diz que não há Scrubber e que a tecla avisa isso; hoje ela acende a ferramenta. **S**

## Funcionou no teste

Undo de cada edição testada; Cut e Nudge nas duas tracks escolhidas; seleção de clipes com Shift; novo marcador pelo
keypad Enter; Memory Locations; Alt+A; Ctrl+]; rolagem; Escape fecha menu sem trocar a ferramenta.
Backspace = Play é escolha do dono (2026-11-20), não defeito.

## O que o trabalho de hoje já cobre

A integração traz ponto marcado e guias ao mover clipe, linha de ganho no clipe, faixa de console, grupos com buses,
Commit/Freeze offline e ordenação de crossfades. **Nenhum item acima está resolvido nela.** Não varri todas as outras branches;
as recentes que listei tratam de plug-ins, mixer e bounce.

## Ordem sugerida

1. Item 1 e 3 juntos (mesma regra de alvo), com testes. São os que estragam material sem avisar.
2. Zoomer (4), Shift-clique (6), rolagem na borda (7), cursor (11).
3. Grupo Edit (2), com plano próprio.
4. Menu do clipe (9) já com Warp… (8).
5. Teclas: 10, 14, 15, 13; transporte (5).
