# Plano: ai.reference_fx_youtube - Referência online (link de vídeo) para o reference_fx

Status: superseded (ADR-0362, 2026-12-09: download removed by the owner)
Written by: architect   Dispatched by: lead   Architect sign-off: architect, 2026-11-22
Entradas: `ai.reference_fx_analysis` (ADR-0339, relatório `sonora.refx/1`), `ai.reference_fx_ui`
(#1224, painel "From reference..."), #1199, #1220, ADR-0324 (vocabulário de notas), ToneMatchRunner
(`ui/tone_match/include/sonora/ui_tone_match/tone_match_runner.h`), `common/platform/.../process.h`.
Depende do #1224: este branch carrega os commits dele até o merge. Só plano e texto de ADR.

## 0. Decisão do dono e enquadramento (2026-11-22)

O dono quer usar um LINK DO YOUTUBE como referência (guitarra e bateria da mix), baixando o áudio
de verdade. O coordenador avisou: viola os termos do serviço, pode envolver direitos autorais, o
áudio vem com perda (AAC/Opus) e o reference_fx hoje não usa rede ("o áudio nunca sai da máquina";
o #1183 removeu código de rede do assistente). O dono confirmou. Este plano desenha a versão
mais SEGURA possível, sem esconder o risco. Não é aconselhamento jurídico; o aviso da UI diz que a
responsabilidade é do usuário. ADR-0350 registra a decisão e o que ela NÃO muda.

Princípios (todos vinculantes, cada um com teste):
1. DESLIGADO por padrão. Preferências > "Permitir referências online" (padrão off, persiste).
   Primeiro uso: diálogo de aviso (termos do serviço, direitos autorais, qualidade com perda) que o
   usuário confirma; a confirmação é gravada com versão do texto (`ack_version`); mudar o texto sobe
   a versão e pergunta de novo.
2. Só por ação explícita: um único link de vídeo colado + clique em "Baixar e analisar". Nunca
   automático, nunca lista/playlist/canal/busca, nunca cookies, login ou conta.
3. DECISÃO DO DONO (2026-11-22, substitui "não empacota"): o baixador (`yt-dlp`) e o `ffmpeg` são
   INSTALADOS COMO DEPENDÊNCIA DE PACOTE (`Recommends` no .deb, lista de pacotes da ISO, oferta no
   install.sh), nunca vendorizados nem embutidos no repositório, e a função segue DESLIGADA por padrão
   em Preferências. Windows: fora (follow-up). O Sonora não atualiza o baixador. Usa o executável: `SONORA_YTDLP` (caminho) ou `yt-dlp` no PATH. Falta -> mensagem clara com o que fazer,
   sem link de download dentro do app. Nenhuma rede dentro do engine nem do `sonora-analyze`.
4. O áudio vai para uma pasta de cache da sessão e é APAGADO ao fim (padrão) ou por escolha
   ("Manter até eu limpar"); nunca redistribuído, nunca enviado, nunca em preset/repo/log.
5. O relatório rebaixa as notas quando a fonte tem perda (ADR-0324) e a UI mostra o aviso junto
   às notas Exact/Matched/Approximate. O link vira nota de origem na biblioteca do dono, não no
   schema.
6. Privacidade/rede: só o pedido do próprio link. O Sonora não define User-Agent, não envia
   telemetria, não consulta outro host, não verifica atualização do baixador.
7. Testes com executável falso, sem rede e sem relógio de parede.
8. Fora do escopo (seção 1).

## 1. Objetivo e experiência  (architect)

Fluxo (Mix Assistant > Espaço > "From reference..." > aba/linha "Link online"):
1. Preferências > Assistente > "Permitir referências online" (off). Com off, a linha "Link online"
   do painel aparece desabilitada com a dica "Ative em Preferências". Nada de rede é tentado.
2. Ligado pela primeira vez: diálogo "Referências online" com 3 pontos (termos do serviço do site
   podem proibir baixar; o áudio pode ter direitos autorais e o uso é sua responsabilidade; o
   áudio vem comprimido com perda e piora a medição de reverb, dinâmica e saturação). Botões:
   "Cancelar" (fica off) / "Entendo, permitir".
3. O usuário cola UM link. Validação local (sem rede): esquema https, host numa lista curta fixa
   (youtube.com, www/m/music.youtube.com, youtu.be), um id de vídeo de 11 caracteres; rejeita
   `list=`/playlist, canal, busca, `@usuario`, caracteres de controle e opções que comecem com `-`.
   O link é normalizado para `https://www.youtube.com/watch?v=<id>` (o resto é descartado, inclusive
   `list`, `t`, parâmetros de rastreio).
4. "Baixar e analisar": executável detectado (versão mostrada: `--version`), etapas "Baixando" ->
   "Convertendo" -> (as de sempre do reference_fx: Separando, Medindo, Ajustando). Cancelável em
   qualquer etapa (mata o grupo de processos).
5. Resultado: o painel do #1224 com um selo fixo "Fonte com perda (AAC/Opus)" e as notas já
   rebaixadas (seção 3.3); o texto do aviso aparece junto das notas, não só no diálogo.
6. Fim: o áudio e os stems da fonte online são apagados (padrão). O relatório, o link normalizado
   e o selo ficam na biblioteca do dono (`references.json`).

Fora do escopo: outros sites (SoundCloud, Spotify, Vimeo...), playlists, canais, busca,
legendas/metadados/miniatura, login/cookies/`--cookies-from-browser`, vídeo (só áudio),
atualização/instalação do `yt-dlp`, proxy configurável, qualquer envio do áudio, nomear artista na
UI, uso em preset distribuído no git, modo agente (ssp) disparar download (o agente nunca baixa).

Critério de aceite: com a preferência off, nenhum processo é criado (teste); com on e o executável
falso, o link vira um relatório com selo de perda e notas rebaixadas; cancelar mata o grupo.

## 2. Design visual  (visual-designer)

N/A - reusa o painel do #1224; só: linha de link com botão, selo "Fonte com perda", diálogo de
aviso (texto da seção 1) e o interruptor em Preferências, no estilo existente (faceplate rules).

## 3. Contratos e integrações  (architect + owner engineer)

ADR reservado: ADR-0350 (`brain/decisions/ADR-0350-reference-fx-online-source.md`, escrito no PR
do contrato junto do código; nesta fatia só a decisão está neste plano). Sem versão de protocolo
nova; sem mudança de formato de sessão. Reservar `sonora.refx/1` amendment (aditivo, ADR-0339
"um campo depois é amendment, nunca edição lateral").

### 3.1 Seam de fonte (neutro, `plugins/analyze` ou `common/`, sem header de plataforma)
`OnlineFetcher` (interface): `start(NormalizedUrl, out_dir) -> handle`, `poll() -> {stage, percent,
state, error_code}`, `cancel()`. Erros tipados: `Disabled`, `NotAcknowledged`, `ToolMissing`,
`ToolTooOld`, `InvalidUrl`, `Unavailable` (privado/removido/região), `Cancelled`, `ToolFailed`
(código de saída + 200 bytes finais do stderr, sem URL). `FakeOnlineFetcher` para testes.
`UrlPolicy` (função pura): valida e normaliza (seção 1.3); testada com tabela de casos.
`OnlinePolicy` (função pura): `allowed(prefs, ack_version)`; a única porta para criar o processo.

### 3.2 Execução do baixador (borda, padrão ToneMatchRunner, no processo da UI)
O processo roda na UI, NÃO no engine nem em `sonora-analyze` (que continua sem rede). Fica em
`ui/tone_match`-irmão novo módulo (`ui/refx_online`), usando `platform::ChildProcess` com grupo de
processos, cancelamento (SIGTERM ao grupo, depois SIGKILL por contagem de polls, sem relógio),
leitura de progresso do stdout. Linha de comando FIXA, montada como vetor de argumentos (nunca
shell, nunca concatenação):

    <exe> --no-playlist -f bestaudio -x --audio-format wav
          --ignore-config --no-write-thumbnail --no-write-subs -o <dir>/ref.%(ext)s
          --progress --newline -- <url-normalizada>

Nota: as flags exatas dependem da versão (desconhecido U1); o plano fixa a INTENÇÃO e o contrato
de teste: `--no-playlist`, `--ignore-config` (não ler config do usuário, que poderia ligar cookies/
proxy), apenas áudio, saída em `<dir>`, `--` antes da URL, ambiente herdado sem alterar proxy (Q3; HOME mantido só se o
executável precisar), diretório de trabalho = `<dir>`, `umask 077`.
O Sonora não passa `--user-agent`, `--referer` nem cabeçalhos. Nada de `--exec`. Nunca roda como
root (recusa se `geteuid()==0`).
Detecção: `SONORA_YTDLP` se definido e executável, senão busca `yt-dlp` no PATH; `--version` com
tempo limite por contagem de polls; versão exibida; abaixo de uma versão mínima configurada em
ADR -> `ToolTooOld` com instrução ("atualize você mesmo").

### 3.3 Qualidade com perda e notas (amendment aditivo a ADR-0339/0324)
`sonora.refx/1` ganha o objeto opcional `source`: `{"kind": "local"|"online_lossy", "codec_class":
"lossless"|"lossy"|"unknown", "grade_policy": "lossy_v1"}`. SEM `url`, SEM caminho (o gate de
privacidade recusa `url` em qualquer profundidade; mantido). Ausente = `local` (compatível).
Regras `lossy_v1` (aplicadas no relatório, não só na UI): teto Approximate para reverb (cauda/
decaimento/pre-delay/wet), dinâmica (crest/envelope) e delay; saturação passa a "Not reached" (a
quantização AAC/Opus e o corte de agudos leem como distorção); EQ acima de ~16 kHz marcada
"não confiável" (corte do codec) e excluída do ajuste; largura/correlação ficam no máximo
Matched (stereo conjunto do codec pode estreitar: Approximate acima de 10 kHz). Nenhuma nota
sobe por causa disso; "Exact" nunca existe no refx (ADR-0339). Os limiares são valores iniciais,
afinados pela suíte sintética (ver 7).
Origem: `codec_class` vem do `ffprobe`-equivalente já usado pelo conversor (codec/bitrate do
arquivo baixado), não do nome da extensão; `unknown` é tratado como `lossy`.

### 3.4 Nota de origem (fora do relatório)
`references.json` (biblioteca do dono, `~/.local/share/sonora/`) ganha por entrada:
`origin: {"kind":"online","url":"<normalizada>","fetched_at":"<UTC>","tool":"yt-dlp <versão>"}`.
Tem a data do download. Nunca vai ao agente, ao preset nem ao git; o painel o mostra e o usuário
pode apagar a entrada. O sha256 do relatório continua sendo o nome do cache.

### 3.5 Preferências
`online_references.enabled` (bool, padrão false), `online_references.ack_version` (int, padrão 0),
`online_references.keep_audio` (bool, padrão false), `online_references.ytdlp_path` (opcional,
sobrepõe o PATH; `SONORA_YTDLP` tem prioridade). Arquivo/formato de prefs existente; chave ausente
= valor padrão (sessões antigas inalteradas).

Entregáveis: cabeçalhos do seam, `UrlPolicy`, `OnlinePolicy`, `FakeOnlineFetcher`, schema
amendment + exemplos válidos/ inválidos, texto do ADR-0350, teste de contrato.
Aceite: teste de contrato verde; o schema aceita `source` e recusa `url`; `UrlPolicy` rejeita
playlist/canal/busca/opção `-x`/host fora da lista.

## 4. Núcleo DAW  (rt-engineer)

N/A - nada no engine nem no caminho de tempo real; o download e a análise rodam na UI e na
ferramenta de análise, fora da thread de áudio. O engine não ganha rede.

## 5. Plugins, DSP, host  (dsp-engineer)

`plugins/analyze`: aplicar `lossy_v1` ao relatório (tetos, saturação Not reached, banda >16 kHz
excluída do ajuste e da distância). `sonora-analyze reference-fx` ganha `--source-kind
online_lossy` (ou lê um sidecar `source.json` na pasta do cache); continua sem rede (teste de
que o binário não faz `connect`: ver 7). Classe de CPU inalterada.
Aceite: um fixture sintético passado por codec com perda (vetor pré-codificado em tree, pequeno)
tem notas <= tetos; o mesmo fixture sem perda mantém as notas de hoje.

## 6. UI  (ui-engineer)

Módulo novo `ui/refx_online`: `OnlineRefController` (QObject fino), `ProcessOnlineFetcher`
(borda), `UrlPolicy`/`OnlinePolicy` do contrato; integra à linha do painel do #1224; diálogo de
aviso; interruptor em Preferências; selo e aviso junto às notas; limpeza do cache ao fim (e na
saída do app e no próximo início, para sobras de falha); botão "Limpar referências online".
Aceite: com a preferência off a linha é inerte; confirmação versionada; cancelar volta ao estado
inicial e apaga o diretório parcial; erro `ToolMissing` mostra a mensagem completa.

## 7. Testes  (tester)

Todos sem rede e sem relógio de parede; rótulos por módulo (ADR-0007 §7).
- `UrlPolicy`: tabela (aceitos: watch, youtu.be, music, m; rejeitados: playlist, `list=`, canal,
  `@x`, `-x`, `javascript:`, http, host parecido `youtube.com.evil.tld`, controle, > 2 KB, id
  errado). Normalização descarta `list/t/si/pp`.
- `OnlinePolicy`: off -> nenhum `ChildProcess` criado (fake conta criações = 0); sem `ack_version`
  atual -> `NotAcknowledged`; ack antigo -> pergunta de novo.
- `FakeYtdlp` (script de shell/binário minúsculo em `tests/data`, apontado por `SONORA_YTDLP`):
  modos `ok` (escreve um WAV/Opus pequeno e imprime progresso), `fail`, `private`, `hang`
  (ignora SIGTERM: prova SIGKILL por contagem de polls), `spam` (stdout enorme: limite de buffer),
  `argv-echo` (grava seus argv: o teste confere a linha de comando exata, `--no-playlist`,
  `--ignore-config`, `--` antes da URL, ausência de cookies/UA/`--exec`, URL normalizada).
- Cancelamento mata o GRUPO (filho do fake também); diretório parcial apagado.
- Ciclo de vida do cache: apagado ao fim por padrão; mantido com `keep_audio`; sobra de falha
  limpa no próximo início; permissões 0700.
- Contrato do relatório: `source.online_lossy` -> notas <= tetos, saturação Not reached; schema
  recusa `url`/`path`; `build_refx_agent_payload` continua recusando `url`.
- Rede: teste de que `sonora-analyze` e o engine não resolvem nomes (ex.: rodar o comando em
  namespace sem rede/`unshare -n` quando disponível; senão, verificação estática de que o alvo
  não linka libcurl/sockets de nome - lista allow em `tools/module-deps.allow`).
- `FakeOnlineFetcher` no controller: etapas, erro, cancelamento (progresso por eventos).
Aceite: `ctest -L refx_online` e `-L analyze` verdes; `tools/local-ci.sh --dry-run` colado no PR.

## 8. QA  (tester)

Com um `yt-dlp` falso e, SÓ como verificação manual do dono, com o real: (a) off por padrão, linha
inerte; (b) aviso na primeira ativação, recusar mantém off; (c) executável ausente; (d) link
inválido e de playlist; (e) cancelar no meio; (f) resultado com selo e notas rebaixadas lado a
lado com a mesma música local sem perda (comparar); (g) o áudio sumiu do disco ao fim;
(h) `ss`/`strace -f -e connect` do sonora-analyze: nenhuma conexão; do engine: nenhuma. Sem
screenshots no git.

## 9. Verificações de qualidade

Sem RT; sem sanitizers novos além de ASan nos testes de processo. Revisão com foco em: injeção de
argumentos (vetor, `--`), vazamento de segredos em logs (a URL pode conter tokens: o log mostra
só o id do vídeo), limpeza do cache em todo caminho de erro, nenhuma chave `url` no payload,
nenhum arquivo > ~500 linhas. Docs: ADR-0350, `docs/` página "Referências online", linha em
`brain/INDEX.md` (no PR do contrato), PRIVACY/README: o que sai e para onde (só o pedido do
próprio baixador do usuário ao serviço).

## 10. Padrões de código

`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`,
`build-lock-and-machine.md`.

## 11. Dependências e ordem

Agrupado por contexto: 2 PRs.
PR-A (contrato, pequeno, funde primeiro, depois do #1224): seam + `UrlPolicy` + `OnlinePolicy` +
fake + amendment de schema + ADR-0350 + teste de contrato.
PR-B (feature completa, uma PR): `lossy_v1` no analyze + `ui/refx_online` + prefs + diálogo +
selo + limpeza + testes + docs. Parte de PR-A.

| Fatia | Agente | Dif. | Risco | Tier | Sub-branch | Parte de | Arquivos |
|---|---|---|---|---|---|---|---|
| A1 contrato: seam, UrlPolicy, OnlinePolicy, fake, ADR-0350, amendment do schema | architect + ui-engineer | M | high (contrato + política de rede/privacidade) | opus | refx-online-contract | #1224 merged | `plugins/analyze/include/sonora/analyze/refx_source.h`, `ui/refx_online/include/...`, `docs/schemas/refx-1.schema.json`, `brain/decisions/ADR-0350-*.md` |
| B1 notas `lossy_v1` e `--source-kind` | dsp-engineer | M | med | sonnet | refx-online-dsp | A1 | `plugins/analyze/src/refx/refx_grades.*`, `cmd_refx.cpp` |
| B2 processo do baixador (borda), detecção, cancelamento, limpeza | ui-engineer | L | high (processo externo, injeção, apagar arquivos) | opus | refx-online-proc | A1 | `ui/refx_online/src/*` |
| B3 prefs, diálogo, linha do painel, selo, nota de origem | ui-engineer | M | med | sonnet | refx-online-ui | A1 | `ui/qt/src/*`, `ui/qt/qml/*` |
| B4 testes e executável falso | tester | M | med | sonnet | refx-online-tests | A1 | `ui/refx_online/tests/*`, `plugins/analyze/tests/*` |
Integrador: `integrator` junta B1-B4 em `refx-online-feature`.
PR único B: "ai.reference_fx_youtube: online reference (opt-in, external yt-dlp, lossy-aware grades)".
PR A: "contracts: reference_fx online source seam and lossy grade policy (ADR-0350)".

## 12. Riscos e perguntas abertas

Riscos (aceitos pelo dono, 2026-11-22): (R1) termos do serviço proíbem baixar fora dos meios
oferecidos; (R2) direitos autorais do áudio; (R3) o serviço muda e o baixador quebra a qualquer
momento (manutenção fora do nosso controle); (R4) um executável externo roda com os privilégios do
usuário: o Sonora só o chama com argumentos fixos e se recusa como root, mas confia no binário que
o usuário instalou; (R5) a URL é dado não confiável (injeção de opção): coberta por `UrlPolicy`,
vetor de argumentos e `--`; (R6) a medição piora com perda e o aviso pode ser ignorado: coberto
pelo teto de notas e pelo selo; (R7) áudio residual no disco após falha: limpeza no início e na
saída; (R8) apagar o diretório errado: o apagamento só atua em `<cache>/online/<uuid>` criado pelo
próprio Sonora, com checagem de prefixo e sem seguir symlinks.

Desconhecido (a pesquisa mede, não se adivinha - para o `researcher`):
- U1 flags e saída do `yt-dlp` por versão (`--ignore-config`, `--no-playlist`, `--progress`,
  `--newline`, formato do progresso, código de saída por erro, `-x --audio-format wav` exige
  ffmpeg: o usuário precisa tê-lo; o ffmpeg já vem na imagem?). Medir com 2-3 versões reais.
- U2 licença do `yt-dlp` (declarada como domínio público/Unlicense; confirmar) e se chamá-lo como
  processo externo cria alguma obrigação: o Sonora não o distribui nem linka.
- U3 distribuição (decidido 2026-11-22): o `.deb` recomenda `yt-dlp, ffmpeg` e a ISO os lista, como
  pacotes da distribuição. Falta: tamanho real na ISO; instalador do Windows (follow-up: yt-dlp.exe
  e ffmpeg pedem decisão de empacotamento e licença próprias).
- U7 licenças: yt-dlp Unlicense (confirmar no pacote); ffmpeg LGPL ou GPL conforme a build do
  Debian (não linkamos, só processo externo; confirmar que isso não gera obrigação).
- U8 manutenção: a versão dos repositórios envelhece e o serviço muda. O aviso do painel diz como
  atualizar: `sudo apt install --only-upgrade yt-dlp` (pacote) ou `yt-dlp -U` (cópia do usuário).
- U4 qual codec/bitrate o serviço entrega hoje (Opus ~130 kbps / AAC ~128 kbps) e o corte de banda
  real, para calibrar os limiares de `lossy_v1` (medir com o fixture sintético codificado).
- U5 a política de uso do serviço e o risco para o usuário (bloqueio de IP, captcha/"confirm you
  are not a bot"): tratado como `Unavailable` com mensagem; sem contornos (sem cookies, sem proxy).
- U6 se o sandbox/rede do app (flatpak, AppArmor da imagem) permite o filho de rede; hoje o runner
  do Tone Match não precisa de rede.

| Pergunta | Padrão recomendado |
|---|---|
| Q1 Apagar o áudio ao fim ou manter? | Apagar ao fim (padrão); "Manter até eu limpar" é opt-in por preferência |
| Q2 Onde mora o executável? | `SONORA_YTDLP`, depois `online_references.ytdlp_path`, depois `yt-dlp` no PATH; pacote da distribuição (ADR-0350), nunca vendorizado |
| Q3 Herdar `http(s)_proxy` do ambiente? | Sim, herdar (é a rede do próprio usuário); o Sonora não configura proxy nem User-Agent; documentar |
| Q4 Aceitar `music.youtube.com`/`youtu.be`? | Sim, só esses 4 hosts; qualquer outro site é recusado (fora do escopo) |
| Q5 Guardar o link no preset exportado? | Não: só na biblioteca local do dono; preset com proveniência `owner_reference` sem URL |
| Q6 O agente (ssp) pode baixar? | Não: só a UI, por ação do usuário; ssp só lê relatórios prontos |
| Q7 Registrar a confirmação do aviso? | Sim, `ack_version` + data local nas prefs; texto versionado |
| Q8 Limite de tamanho/duração? | Recusar > 20 min ou > 200 MB (`--max-filesize`, checagem de duração antes) para não encher o disco; ajustável só em ADR |
| Q9 Qualidade mínima aceitável? | Sem mínimo: o relatório rebaixa; sinalizar "inadequado" se a banda útil < 12 kHz |
| Q10 Pedir ao dono para rever o aviso com um advogado? | Recomendado, fora do escopo técnico; o texto vive em um único arquivo para troca fácil |

## 13. Pronto =
- [ ] PR-A (contrato) mesclado, depois do #1224
- [ ] B1-B4 mescladas no branch de feature pelo integrador
- [ ] testes da seção 7 verdes (comandos e saída no PR)
- [ ] cenários de QA da seção 8 feitos (a verificação com o `yt-dlp` real é do dono)
- [ ] verificações da seção 9 reportadas
- [ ] `tools/pre-pr.sh` limpo; nenhum arquivo > ~500 linhas
