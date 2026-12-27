# Usabilidade: sessões, arquivos, bounce, áudio e instalação - 2026-12-27

Só estudo: nada foi alterado, compilado ou commitado. Código lido em
`integration/2026-12-27` (`91e4056e0`). Os testes rodaram no pacote instalado
(`6482701d4`, sem as correções da integração), backend `fake`, HOME e soquete
descartáveis. Os logs `/tmp/sonora-run.*` do dono (32 partidas, 25 a 27/12) e o estado
do PipeWire foram só lidos.

**R** = reproduzido. **L** = visto nos logs reais. **V** = verificado no código.
**I** = inferido, falta testar. Tamanho: S um lugar, M um módulo, L vários módulos.

## Já corrigido na integração (não compilei nem testei)

Da auditoria `2026-12-27-audit-session-agent.md`, a integração traz código para: 1
(autosave antigo), 2 (suspensão), 3, 4, 5 (`--open` com motivo), 6 (espera do motor), 7,
8, 9 (Play through), 10, 11 (declique) e 16. Sem mudança: **12** (o pacote não liga o
agente), **13** (comparar bounce com referência), **14** (app instalado atrás da main) e
**15** (número de bounce reutilizado). O 2 e o 9 ficam incompletos: itens 1 a 3 abaixo.

## Lista por gravidade

| # | Problema | Gravidade | Tam. | Base |
|---|---|---|---|---|
| 1 | O som não segue a saída escolhida no sistema; o fone continua sendo escolha manual | Crítica | M | V |
| 2 | O motor para quando o PipeWire muda o buffer; aconteceu em 2 de 32 partidas | Crítica | S/M | L |
| 3 | Com o telefone ouvindo, fone que cai deixa tudo mudo, e não volta sozinho | Crítica | S | V |
| 4 | Fechar uma sessão sem nome perde o trabalho na prática | Crítica | M | R |
| 5 | Sem PipeWire, abre com placa de som falsa e não avisa | Alta | S | R |
| 6 | Falha ao iniciar pelo ícone não mostra nada | Alta | S | R |
| 7 | "Record folder" das Preferências é ignorada pelo app instalado | Alta | S | R |
| 8 | File > Open não alcança sessões em outras pastas nem versões e backups | Alta | M | V |
| 9 | Duplo clique com o Sonora aberto não abre o arquivo | Alta | M | R |
| 10 | Bounce não informa loudness nem pico; alvo não atingido passa calado | Alta | M | R |
| 11 | Fechar a janela não pergunta por edições não salvas | Média | S | V |
| 12 | Save As e Save Copy In não deixam escolher a pasta ou outro disco | Média | M | V |
| 13 | Import Audio só lê WAV e MP3; recusa FLAC e AIFF que o próprio bounce grava | Média | M | V |
| 14 | MIDI só entra como sessão nova; arrastar áudio para a tela não funciona | Média | M | V |
| 15 | Se o motor cair e voltar, a sessão não é reaberta | Média | M | I |
| 16 | Normalização limita pico de amostra, não true peak | Média | S | R |
| 17 | Um valor inválido em `engine-settings.conf` impede o app de abrir | Média | S | R |
| 18 | Cópias "recovered" do autosave nunca são apagadas | Baixa | S | V |
| 19 | Fone em modo de chamada (mono) toca só o canal esquerdo | Baixa | S | I |
| 20 | Pasta de logs nova a cada partida, nunca limpa | Baixa | S | L |

## Detalhes

### 1. Saída do sistema
- O motor liga suas portas direto ao aparelho (`jack_backend.cpp`,
  `connect_outputs_in_order`). Trocar a saída no GNOME move os outros programas, não o Sonora.
- Sem escolha, `select_playback` (`contracts/backend/.../playback_device.h`) usa a placa
  de entrada. As partidas nos logs gravam do "Built-in Audio", então a saída é o notebook.
- Na leitura de hoje, a saída preferida do sistema era um aparelho Bluetooth
  (`bluez_output...`) e a ativa era a interna. O Sonora não consulta nenhuma das duas.
- A integração cria Preferences > Play through, com padrão "Same as the input device" e
  sem opção "seguir o sistema".
- **Reproduzir**: entrada no notebook, trocar para o fone nas configurações do GNOME, dar play.
- **Correção**: opção "Seguir a saída do sistema", como padrão quando não há interface USB,
  lendo `default.audio.sink`; mostrar a saída em uso na barra, não só nas Preferências.
  Muda o contrato e o ADR-0248.

### 2. Mudança de buffer
- Logs de 25/12 10:09 e 26/12 18:29: `the audio server changed its buffer size mid-session
  (2048 -> 1024 frames)`, menos de 1 s após o início, e o motor encerrou. Nas duas o log
  termina sem sessão aberta.
- `PeriodGuard::admit` fixa o tamanho do primeiro bloco e trata outro como fatal. Nada no
  código pede ao PipeWire que mantenha o tamanho.
- Com a integração o motor reabre o áudio, mas mostra "save and restart Sonora so the
  plug-ins run at the new buffer" (`audio_recovery.cpp`): o dono ainda precisa reiniciar.
- **I**: ligar um fone Bluetooth pode mudar o tamanho do bloco e cair no mesmo caso.
- **Correção**: pedir tamanho fixo (`node.lock-quantum`) e só aceitar o primeiro bloco
  depois que ele estabilizar; depois, reabrir os plug-ins no tamanho novo sem reiniciar.

### 3. Fone que cai com o telefone ouvindo (defeito na integração)
- `sonora-phone` liga-se a `sonora:out_1/out_2` (`jack_tap.h:22`). Quando o fone some,
  `connected_output_count()` continua maior que 0, e `connect_outputs`
  (`device_policy.cpp`) não religa nada nem avisa.
- Quando o fone volta, `return_to_output()` (`switchable_backend.cpp`) desiste porque
  `playback_device()` está vazio. O mesmo vale para qualquer programa ligado às saídas.
- **Correção**: contar só ligações a portas físicas e tratar "nenhuma saída física" como
  motivo para religar. Teste: tap ligado, aparelho some, aparelho volta.

### 4. Sessão sem nome
- **Reproduzido**: criar 3 tracks sem salvar e fechar. O autosave fica em
  `Sessions/Untitled/Session File Backups/Untitled.autosave.sonora`. Ao abrir de novo vem
  uma sessão vazia, sem aviso.
- `list_unsaved_recordings` (`session_files.cpp`) só lista pastas com WAV. Com WAV,
  `openRecordingFolder` abre tracks vazias e não lê o autosave: mix, plug-ins e edição não
  voltam. `docs/user/autosave-and-restore.md` declara isso como limite.
- **Correção**: listar pastas sem nome que tenham autosave, abrir o autosave, e oferecer na
  partida seguinte "Recuperar a sessão não salva".

### 5. Placa de som falsa
- **Reproduzido** com `pw-cli` falhando: o lançador usa `--backend fake` e escreve isso só
  no stderr. A tela aberta com esse backend não mostra nenhum aviso. Esse backend simula
  uma interface de 18 entradas com tons, então gravaria tons no lugar da banda.
- **Correção**: no desktop, usar `jack` mesmo assim (a integração tenta reabrir o áudio) e
  mostrar "sem servidor de áudio". `fake` só quando pedido.

### 6 e 17. Falha ao iniciar
- **Reproduzido**: `autosave_interval_s=abc` faz o motor recusar a partida. A mensagem é
  boa, mas vai para o stderr; pelo ícone nada aparece. Só a checagem de tempo real e "já
  está aberto" usam `notify-send`.
- **Correção**: a mesma notificação para toda saída com erro do lançador, com o motivo e o
  caminho do log. Para valor inválido: usar o padrão, guardar o arquivo e avisar.

### 7. Record folder
- **Reproduzido**: com `record_folder` definido, a sessão nova foi para `~/Sessions`. O
  motor sem `--sessions` usou a pasta certa.
- `packaging/linux/sonora` sempre passa `--sessions "$HOME/Sessions"`, e `main.cpp:975-985`
  descarta a preferência quando a opção existe.
- **Correção**: tirar `--sessions` do lançador (o padrão do motor já é `~/Sessions`) e
  cobrir em `tools/test-launcher-open.sh`.

### 8. File > Open
- A lista mostra só `<pasta>/<pasta>.sonora` dentro de `~/Sessions` e da Record folder, e o
  painel não tem "Procurar". As sessões de trabalho do dono estão em `/mnt/dados/gravacoes`.
- A pasta `uofend-oficial` tem mais de 20 arquivos `.sonora` (`ANTES-...`); nenhum deles
  apareceria na lista, nem os backups. O aviso novo "autosave kept at..." cita um arquivo
  que a tela não sabe abrir.
- **Correção**: botão "Procurar..." com o diálogo do sistema (Import Session já usa), lista
  de recentes por caminho, e "Versões e backups" por sessão, com data.

### 9. Duplo clique com o app aberto
- **Reproduzido**: aparece "Sonora is already running; close it or open the session from
  File > Open" e o arquivo não abre. Com o item 8, File > Open pode nem alcançá-lo.
- **Correção**: o lançador entrega o caminho à janela aberta, que vem à frente e usa a
  proteção de edições não salvas que já existe.

### 10 e 16. Relatório do bounce
- `bounce_sink.cpp:170-173` calcula loudness, pico e ganho, e nenhum outro código os lê. A
  janela mostra só nome, caminho e falhas de áudio.
- **Reproduzido**: pedido 0 LUFS, saiu -2,5 LUFS por causa do limite de pico, e a resposta
  foi só "ok". A janela abre com Normalise ligado em -9 LUFS, então isso pode ocorrer no uso normal.
- **Reproduzido**: esse arquivo tem pico de amostra -1,0 dBFS e true peak -0,1 dBFS.
- **Correção**: enviar e mostrar LUFS, true peak e ganho aplicado, com aviso "alvo não
  atingido: faltaram X dB"; limitar por true peak.

### 11. Fechar com edições
- O botão de fechar e `app.quit` saem direto. Para sessão com nome, o autosave final
  protege e volta na próxima abertura, então não há perda; mas o dono não sabe disso, e a
  edição que ele quis abandonar também volta. Sem nome, é o item 4.
- **Correção**: Salvar / Não salvar / Cancelar quando houver edição.

### 12. Save As
- `saveAsRoot()` usa sempre a pasta ao lado da sessão atual. Copiar para um HD externo exige
  o gerenciador de arquivos.
- No mesmo disco o áudio é ligado por hard link: a "cópia" não protege contra defeito do
  disco, e a tela não diz isso.
- **Correção**: escolher a pasta; dizer se o áudio foi copiado ou ligado.

### 13 e 14. Importar
- `import_model.cpp` responde "Cannot import yet: only WAV and MP3 files" para FLAC, AIFF,
  OGG, M4A e CAF.
- `.mid`, `.aaf`, `.ptx` e `.omf` entram por Import Session, que cria outra sessão. Não há
  como pôr um MIDI numa track da sessão aberta.
- Há `DropArea` em janelas de referência, nenhuma na tela de edição.
- **Correção**: FLAC e AIFF primeiro; soltar arquivos na edição com o mesmo importador; MIDI
  na sessão aberta como tarefa própria.

### 15. Motor que caiu e voltou
- A integração reinicia um motor que morre, mas `SessionLaunch` decide uma vez só, na
  abertura. O motor novo começa com sessão vazia.
- **I**: a janela passaria a mostrar a sessão vazia. Testar matando o motor `fake`.
- **Correção**: ao reconectar a um motor novo, reabrir a sessão com o autosave e avisar.

### 18 a 20. Menores
- `session_folder.cpp` grava `.autosave.recovered-<data>` e a limpeza não reconhece esse
  nome. Em `uofend-oficial` há 30 dessas; a pasta de backups inteira tem 224 MB. Manter as
  últimas N e mostrá-las no item 8.
- Com saída mono, `connect_outputs_in_order` liga só `out_1`. Somar L e R ou avisar.
- Há 32 pastas `/tmp/sonora-run.*`. Usar `~/.local/state/sonora/logs`, guardar as últimas
  10 e oferecer "Abrir log".

## O que funciona (testado)

- Offline duas vezes: arquivos idênticos byte a byte. Offline e tempo real: diferença zero
  em 6 s (1 track mono, sem plug-ins).
- WAV 16/24/32, FLAC, MP3 e conversão para 44,1 kHz saíram legíveis; os normalizados a -9
  mediram -9,0 (WAV) e -9,1 (MP3).
- Nenhum bounce nos logs do dono terminou com falha de áudio.
- Segunda partida não derruba a primeira; pasta sem conteúdo é removida ao sair.

## Ordem sugerida

1. **Antes do próximo .deb**: 3, 5, 6, 7 (pequenos) e a parte S do 2.
2. **Não perder trabalho**: 4, 8, 9, 11, 15, num pacote de abertura e recuperação.
3. **Fone**: 1 e o resto do 2, com plano e emenda do ADR-0248.
4. **Bounce**: 10 e 16, junto com 13 e 15 da auditoria anterior.
5. **Importar e Save As**: 12, 13, 14.

## Não verificado

- Áudio real, Bluetooth e suspensão: não toquei no áudio da máquina.
- O comportamento da integração em execução: só leitura de código.
- Bounce offline contra tempo real com plug-ins, automação e a sessão do dono.
- Import de AAF/PTX com arquivos reais.
- Instalar, atualizar e remover o .deb: só li os scripts. O canal de atualização segue sem
  endereço nem chave (item 14 da auditoria), então atualizar continua manual.
