# Plan: app.about_and_update_check - Tela Sobre e checagem de atualização

Status: approved   (padrões recomendados da seção 12 valem até o dono decidir diferente)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-11-22
Pedido do dono (2026-11-22): tela "Sobre" com versão, build id, data, licença GPL-3.0 e créditos; checagem de atualização que permita ao Sonora se atualizar. Sem telemetria.
O item não existe em `planning/progress.json` (`tools/progress.sh get` diz "unknown item id"): o coordenador cria o item e as linhas de BACKLOG; este plano não edita nenhum dos dois.

## 1. Goal and user experience  (architect)

Estado hoje (confirmado por grep em `ui/qt/qml` e `ui/qt/src`): não há tela Sobre nem
`applicationVersion`. O que existe e é reaproveitado:
- `cmake/SonoraPackaging.cmake`: versão via `git describe --match 'v[0-9]*'` (ou `SONORA_PACKAGE_VERSION`), formato Debian `1.2.3+4.gabc`, sem relógio.
- `tools/build-iso.sh stamp_build_id`: build id `AAAAMMDD.<sha9>[-dirty][-dev]` (data do commit, não do relógio), gravado em `/usr/share/sonora/build-id` e lido por `image_build_id()` (`engine/app/include/sonora/plugin_paths.h`, ADR-0012: o cache do catálogo de plugins usa essa chave).
- `tools/package-plugins.sh` tem uma terceira cópia da lógica de versão (`SONORA_VERSION`/`git describe`).
- `LICENSE` é a GPL-3.0 completa; cabeçalhos SPDX `GPL-3.0-or-later`.
- Updates: ADR-0035 (apt, política; o updater apt foi rebaixado), ADR-0044 (A/B da imagem, `sonora-update`, bundle assinado com `gpgv`), ADR-0101 (probe `sonora-session-open`), ADR-0290 (.deb CPack, snapshot fixo, `release-packages.yml` anexa .deb/.tgz/SHA256SUMS à release do GitHub), `tools/update.sh` (dev loop por git). Instalador do Windows: NÃO existe (desconhecido, seção 12). O PR #1183 (aberto) remove cliente de API, chaves e OpenSSL do assistente: o app hoje não tem código de rede, e esta feature não pode reintroduzir um caminho de rede no engine.

Fluxo do usuário:
1. Menu Sonora > "Sobre o Sonora": janela com nome, versão (`1.2.3+4.gabc`), build id, data do commit, canal de instalação (pacote .deb / instalador Windows / imagem / checkout de desenvolvimento), licença "GPL-3.0-or-later" com botão "Texto da licença" (embute o `LICENSE`), créditos (equipe, bibliotecas de terceiros e suas licenças) e o estado da atualização. Se UI e engine (processos separados, ADR-0007) reportam versões diferentes, a tela mostra as duas e um aviso "reinicie o Sonora".
2. Preferências > "Atualizações": três níveis, padrão **Desligado**: Desligado (nenhuma conexão), "Avisar quando houver versão nova", "Baixar em segundo plano". Instalar exige sempre clique do usuário. Na primeira execução aparece um aviso não modal, uma vez, perguntando; antes da resposta não há tráfego de rede.
3. "Verificar agora" no Sobre é ação do usuário e vale como consentimento daquela checagem, mesmo com o nível Desligado.
4. Há versão nova: "Sonora 1.3.0 disponível, notas da versão" e botão "Instalar e reiniciar" (ou, na imagem, "Abrir atualizador do sistema"). O botão fica desabilitado, com o motivo, durante gravação ou reprodução, com sessão com alterações não salvas, ou quando o estado não puder ser determinado (falha fechada). "Instalar e reiniciar" passa pelo fluxo normal de fechar sessão (pergunta de salvar), instala, reabre.
5. Falha em qualquer verificação (assinatura, hash, tamanho, expirado): nada é instalado, a UI mostra o motivo em linguagem simples, a versão atual segue intacta.

Fora de escopo: telemetria de qualquer tipo, atualização silenciosa sem clique, atualização de plugins de terceiros, atualização durante gravação, loja de pacotes, atualizador apt na imagem (ADR-0101 mantém rejeitado), troca do dev loop (`tools/update.sh` fica como está; o canal "dev" só mostra o commit e não checa a rede).
Acceptance: seção 7; cada fatia lista seu comando.

## 2. Design  (visual-designer)

Tela Sobre = janela modal pequena no estilo das janelas de Preferências (`PreferencesWindow.qml`), nomes próprios, sem marca, sem logotipo de terceiros; ícone é `packaging/linux/org.sonora.Sonora.svg` (original). Linhas "rótulo : valor" selecionáveis com botão "Copiar informações" (versão, build id, canal, SO) para relato de bug. Seção "Atualizações" com estados: Desligado / Verificando / Em dia / Disponível / Baixando (progresso) / Pronto para instalar / Bloqueado (motivo) / Erro (motivo). Seção "Créditos" rolável. Spec curta `brain/research/about-screen-spec.md` NÃO é necessária; o designer entrega o esboço no PR (screenshots não são commitadas).
Deliverables: `ui/qt/qml/AboutWindow.qml`, `ui/qt/qml/UpdateStatusRow.qml`, seção em `PreferencesWindow.qml` (ou componente novo `PreferencesUpdates.qml`, o arquivo já é grande).
Acceptance: cena de teste renderiza os 8 estados com `UpdateModel` falso.

## 3. Contracts and integrations  (architect + owner engineer)

Decisões (ADR-0343 versão/Sobre e ADR-0344 checagem de atualização, reservados pelo coordenador; protocolo 112):

**3.1 Fonte única de versão.** Novo módulo neutro `common/version` (C++17 puro, ADR-0008: sem macro de plataforma). `cmake/SonoraVersion.cmake` é a única lógica: lê `SONORA_VERSION` explícito, senão `git describe --tags --match 'v[0-9]*'`; build id = `AAAAMMDD.<sha9>[-dirty]` da data do commit (mesma regra de `build-iso.sh`, sem relógio, build reprodutível); gera `sonora/version.h` (`constexpr` strings: `kVersion`, `kBuildId`, `kCommitDate`, `kLicenseSpdx`) e `ABI` de teste. `SonoraPackaging.cmake` passa a incluir esse arquivo (remove sua cópia); `tools/build-iso.sh` e `tools/package-plugins.sh` chamam `tools/build-id.sh` (novo, fonte da mesma fórmula) e um teste compara CMake x script no mesmo commit. A imagem continua gravando `/usr/share/sonora/build-id`; o canal "imagem" lê esse arquivo (já existe `image_build_id`). Árvore sem git/sem tag: `0.0.0+unknown`, nunca falha o build.
Canal de distribuição: constante de compilação `SONORA_CHANNEL` = `deb | windows | image | dev | tgz` (padrão `dev`); CPack/instalador/ISO a definem. O app nunca adivinha o canal em runtime por heurística de caminho.

**3.2 Fio.** Par de mensagens `about.get` / `about.info` em `contracts/api` (versão, build id, data, canal, protocolo, licença do engine) para a UI mostrar o que o engine realmente roda. Protocolo 112 (reservado; `kProtocolVersion` era 111). Fake no `FakeEngine` e teste de conformidade (`contracts/api/conformance`). A UI usa o `version.h` próprio para a sua parte.

**3.3 Formato do manifesto (JSON estrito, `common/json`, ≤ 64 KiB).** Em `common/update/include/sonora/update/manifest.h`:
```
{"schema":1,"product":"sonora","channel":"stable","issued":"2026-11-22","expires":"2027-02-22",
 "latest":{"version":"1.3.0","build_id":"20261120.abcdef123","notes_url":"https://.../notes/1.3.0",
           "min_supported":"1.0.0"},
 "revoked":["1.2.1"],
 "artifacts":[{"kind":"deb","arch":"amd64","url":"https://.../sonora_1.3.0_amd64.deb","sha256":"<64 hex>","size":123456},
              {"kind":"windows-installer","arch":"x64","url":"...","sha256":"...","size":0},
              {"kind":"image-bundle","note":"use sonora-update","version":"1.3.0"}]}
```
Assinatura destacada `manifest.json.sig` sobre os bytes exatos do manifesto. Algoritmo recomendado: **Ed25519** (chave pública embutida no app, até 2 chaves: atual e próxima, para rotação; rotação assinada pela chave antiga). Verificador atrás de `SignatureVerifier` (injetado), implementação por biblioteca pequena vendorizada ou `libsodium` (decisão e licença: DESCONHECIDO, seção 12; a imagem usa `gpgv`, ADR-0044, mas `gpgv` não existe no Windows e OpenSSL está sendo removido pelo #1183). O manifesto nunca é parseado antes de a assinatura passar.
Regras de aplicação: versão `latest` > atual (comparação semver, sem rebaixar por padrão; "reverter" é ação explícita do usuário para versão guardada localmente); `revoked` contém a versão atual => aviso forte; `expires` vencido => aviso "não foi possível confirmar que é a última", nunca instala; só `https`; `size` e `sha256` conferidos no download antes de qualquer execução; `url` com redirecionamento só para https.

**3.4 Interfaces (injetadas, `common/update`).** `ManifestSource` (GET de bytes com limite de tamanho e timeout), `PackageFetcher` (download para arquivo temporário com progresso e cancelamento), `SignatureVerifier`, `Sha256` (`common/platform` ou vendorizado), `UpdateApplier` (por canal), `ActivityGate` (gravando/tocando/sessão suja; falha fechada), `UpdateSettings` (nível, URL base, última checagem), `Clock`. Nada de singleton; testes usam fakes.

**3.5 URL base.** Configurável, não amarrada a fornecedor: padrão compilado `SONORA_UPDATE_BASE_URL` (vazio até o dono definir => checagem desabilitada e o Sobre diz "atualizações não configuradas"), sobrescrita por `UpdateSettings` e por `/etc/sonora/update.conf` (administrador; vazio = desabilitado em definitivo). Caminho fixo sob a base: `<base>/<channel>/manifest.json` e `.sig`.

**3.6 Privacidade (contrato testável).** A checagem é um GET sem corpo, sem cookies, sem parâmetros de consulta, com `User-Agent` fixo `Sonora-update-check` (sem versão, sem SO, sem id de máquina, sem id de sessão). O canal só aparece no caminho. O servidor vê, inevitavelmente, IP e horário: isso é dito em Preferências e na documentação. Nada é enviado do projeto, da sessão ou do usuário. Sem cabeçalho condicional que identifique versão (ETag/If-None-Match é permitido apenas com o valor devolvido pelo servidor; padrão: não usar).

**3.7 Onde roda.** Tudo no processo da UI (Qt), em `QNetworkAccessManager` assíncrono e uma thread de trabalho para hash/verificação; o engine não ganha dependência de rede (`tools/module-deps.allow` não muda para engine; a CI barra). Nada toca o caminho de tempo real nem `Session::process()`. Se `Qt6::Network` não puder ser usado, alternativa: fetcher em `libcurl` na UI (seção 12).

**3.8 Helper privilegiado.** Instalar .deb exige root. `packaging/linux/sonora-apply-update` (script/binário pequeno, chamado por `pkexec` com política polkit `org.sonora.apply-update.policy`) recebe só o caminho do pacote e **refaz** a verificação (sha256 contra o manifesto assinado que ele próprio revalida) antes de `apt-get install -y --allow-downgrades ./pkg.deb`. A UI sem privilégio nunca é a única barreira. Rollback: antes de instalar, o helper copia o .deb atual (ou reconstrói a versão anterior do cache de pacotes do app em `~/.local/share/sonora/updates/previous/`) e `sonora-apply-update --rollback` reinstala o anterior; falha de `postinst` reverte automático.

Deliverables / paths: `common/version/`, `cmake/SonoraVersion.cmake`, `tools/build-id.sh`, `common/update/include/sonora/update/*.h` (somente cabeçalhos e fakes), `contracts/api/include/sonora/api/about.h`, `FakeEngine`, teste de conformidade, ADR-0343, ADR-0344.
Reserved numbers (ADR, protocol, format): ADR-0343 e ADR-0344, protocolo 112, manifesto `schema` 1.
Acceptance: `tools/micro-build.sh` no PR de contrato; teste de contrato do fake `about.get` verde; teste de parse do manifesto com os vetores dourados da seção 7.

## 4. DAW core  (rt-engineer)
Engine: só responder `about.get` no thread de controle (`engine/control`), valores de `version.h` e `image_build_id`. N/A para o caminho de tempo real: nada novo em `Session::process()`, nenhuma alocação/lock novo; o engine não abre socket. O estado "gravando/tocando" que alimenta `ActivityGate` já existe no modelo da UI (transporte); se precisar de um campo novo no snapshot, é amendment pedido ao dono do contrato, não edição lateral.
Deliverables: `engine/control/` handler `about.get` + teste.
Acceptance: `ctest -L control` verde; `rg -n "socket|curl|QNetwork" engine/` sem resultado novo.

## 5. Plugins, DSP, host
N/A - nenhum processador. Efeito colateral a anotar: trocar de versão muda o BUILD_ID da imagem e invalida o cache de plugins (ADR-0012), comportamento esperado.

## 6. UI  (ui-engineer)
`AboutWindow.qml`, `UpdateModel` (C++, `ui/qt/src/update_model.{h,cpp}`: máquina de estados do seção 2 sobre `common/update`), `QtManifestSource`/`QtPackageFetcher` (borda, `QNetworkAccessManager`), seção de Preferências "Atualizações", item de menu "Sobre o Sonora", aviso de primeira execução, `ActivityGate` ligado ao transporte e à sessão. Strings no mesmo idioma/mecanismo do restante da UI (se houver i18n, DESCONHECIDO: verificar antes de escrever strings). Créditos vêm de `THIRD-PARTY-NOTICES` (arquivo novo, gerado/revisto a mão; lista completa é DESCONHECIDA, ver seção 12) embutido como recurso Qt.
Acceptance: `tools/build-slot.sh` + micro build do alvo UI; teste de cena renderiza os estados; `ctest -L ui` verde.

## 7. Tests  (tester)
Todos sem relógio e sem rede real (regra testing-and-flakes): servidor falso em processo (`FakeManifestSource` por injeção) e, na borda Qt, um servidor HTTP local em loopback dirigido por eventos.
- Versão: CMake e `tools/build-id.sh` dão o mesmo id no mesmo commit; árvore suja dá `-dirty`; sem git dá `0.0.0+unknown`.
- Manifesto, vetores dourados: assinatura válida passa; 1 bit alterado, assinatura de outra chave, `.sig` ausente, manifesto truncado, > 64 KiB, JSON inválido, `schema` desconhecido, versão menor/igual (sem oferta), `revoked`, `expires` vencido, URL `http`, redirecionamento para `http`, `size` diferente, sha256 errado, rotação de chave (chave nova assinada pela antiga).
- Privacidade: o servidor falso captura a requisição e o teste exige exatamente: método GET, caminho `<channel>/manifest.json` ou `.sig`, UA fixo, sem corpo, sem cookie, sem query, sem cabeçalho de versão. Nível Desligado: contador de chamadas do `ManifestSource` = 0 do início ao fim (incluindo primeira execução antes da resposta).
- Bloqueio: gravando, tocando, sessão suja e `ActivityGate` indeterminado => `install` recusa com motivo; nunca instala sem consentimento (nível "baixar em segundo plano" não instala).
- Estados do `UpdateModel`: transições, cancelamento do download, falha no meio, retomada.
- Helper (`sonora-apply-update`): teste em contêiner (`tools/test-deb-container.sh` como modelo): pacote bom instala, pacote adulterado é recusado pelo helper mesmo com a UI mentindo, rollback restaura a versão anterior, falha de `postinst` reverte.
- Canal imagem: nenhum caminho de código chama apt/dpkg quando `SONORA_CHANNEL=image`.
- Módulo: `common/update` e `common/version` são neutros (job MSVC `windows-latest` os compila e testa); `module-deps.allow` atualizado; labels `update`/`version` no `CMakeLists.txt` raiz.
Deliverables: `common/update/tests/`, `common/version/tests/`, `ui/qt/tests/update_*`, `tools/test-apply-update.sh`.
Acceptance: `tools/micro-build.sh` do PR e os comandos acima impressos no corpo do PR; `tools/local-ci.sh --dry-run` colado.

## 8. QA  (tester)
1. Instalar o .deb N, publicar manifesto N+1 assinado em servidor local, "Verificar agora" => oferta; "Instalar e reiniciar" => versão N+1 no Sobre (UI e engine iguais).
2. Gravar uma take e tentar instalar: botão bloqueado; após parar, habilita. A take não se perde.
3. Corromper o .deb no servidor: recusa, versão atual intacta. Idem assinatura inválida.
4. Rede fora do ar: mensagem clara, app normal, sem travar a UI (teste com a UI em 60 Hz).
5. Nível Desligado com `strace -f -e trace=network` (ou equivalente) durante 10 min de uso: nenhuma conexão. Checagem acionada: exatamente uma conexão ao host da base.
6. Rollback depois de uma atualização boa. 7. Imagem (QEMU): o botão abre o `sonora-update`, o app nunca chama apt.
Screenshots não são commitadas.

## 9. Quality checks
RTSan/TSan: o novo código roda em thread própria da UI; TSan na fatia D/E. Auditoria RT (rt-safety-auditor): confirmar que nada novo está no grafo de `Session::process()`. Code-review: segurança do verificador (comparação em tempo constante, sem parse antes de verificar), do helper privilegiado (argumentos, caminho temporário, TOCTOU: o helper abre e verifica o mesmo descritor) e de privacidade (diff do que sai na rede). Arquivos < ~500 linhas (`PreferencesWindow.qml` já é grande: a seção entra em componente novo). Docs: `docs/` guia do usuário (privacidade, como desligar), `brain/INDEX.md` linha do ADR (coordenador), ADR-0290 e ADR-0101 recebem nota de referência cruzada.

## 10. Code standards
`.claude/rules/code-structure.md`, `testing-and-flakes.md`, `gates-and-checks.md`, `design-faceplates.md` (nomes próprios, sem marcas); ADR-0008 (módulos neutros), ADR-0007 (DAG), ADR-0061 (gate = micro build).

## 11. Dependencies and order

Agrupado por contexto (um PR por contexto; ordem de entrada):

| PR | Contexto | Fatias | Dif. | Risco | Tier | Sub-branch | Começa de | Arquivos |
|---|---|---|---|---|---|---|---|---|
| 1 | Contrato | C0: `common/version` (cabeçalho + cmake), `about.h` + fake + conformidade, headers e fakes de `common/update`, manifesto e ADR-0343/0344 | M | high (contrato, build) | opus | `plan/about-c0` | origin/main | `contracts/api`, `common/version`, `common/update`, `cmake/`, ADR |
| 2 | Versão + Sobre (feature ponta a ponta) | A: fonte única (CMake, `tools/build-id.sh`, ISO/CPack/plugins usam) | M | high (build system) | opus | `plan/about-a` | PR 1 | `cmake/`, `tools/`, `packaging` |
| 2 | idem | B: `about.get` no engine | S | med | pleno | `plan/about-b` | PR 1 | `engine/control` |
| 2 | idem | C: AboutWindow, menu, créditos, aviso | M | low | pleno | `plan/about-c` | PR 1 | `ui/qt/qml`, `ui/qt/src` |
| 3 | Checagem e aviso (sem aplicar) | D: `common/update` (parse, semver, verificação, máquina de estados, política) | M | high (segurança) | opus | `plan/upd-d` | PR 1 | `common/update` |
| 3 | idem | E: borda Qt (fetcher, `UpdateModel`, Preferências, aviso 1a execução, ActivityGate) | M | med | pleno | `plan/upd-e` | PR 1 | `ui/qt` |
| 3 | idem | G: `tools/sign-manifest.sh`, `tools/publish-update-manifest.sh`, `tools/test-update-manifest.sh`, doc de publicação | M | med | pleno | `plan/upd-g` | PR 1 | `tools/`, `docs/` |
| 4 | Aplicar no Ubuntu (.deb) | F: `sonora-apply-update` + polkit + rollback + `UpdateApplier` deb + teste em contêiner | L | high (instala pacote, root) | opus | `plan/upd-f` | PR 3 | `packaging/linux`, `ui/qt` |
| 5 | Imagem (parcial: precisa de hardware/QEMU e do escritor de `session-open`) | I: botão chama `sonora-update`; estado lido de `/etc/sonora-release`; sem apt | M | med | pleno | `plan/upd-i` | PR 3 | `ui/qt`, `iso/` |
| 6 | Windows (parcial: decisão do dono e instalador inexistente) | H: `UpdateApplier` do Windows | L | high | opus | `plan/upd-h` | PR 3 | `ui/qt`, `packaging/windows` |

Ordem: 1 -> 2 e 3 em paralelo (arquivos diferentes; 2 não depende de 3) -> 4 -> 5 e 6 quando liberados. Por que PR 3 sem PR 4 é um PR completo: é a feature "saber que há versão nova e onde baixar" de ponta a ponta (opt-in, assinatura, UI). O desejo de "se atualizar sozinho" só se completa no PR 4 (Ubuntu), dito no título e no corpo.
Integrator: um por PR de várias fatias (PR 2 e PR 3). Single PR titles: "contracts: version single source, about.get, update interfaces (ADR-0343, ADR-0344, protocol 112)"; "app: About screen and single version source"; "app: opt-in update check, signed manifest (notify only)"; "app: apply updates on Ubuntu .deb with rollback"; "app: image channel update (partial, needs hardware)"; "app: Windows update (partial, owner decision)".
Estimativa de CI: 6 PRs contra os cerca de 25 itens se fosse um por item.

## 12. Risks and open questions

| Questão | Padrão recomendado |
|---|---|
| Hospedagem do manifesto e pacotes (Firebase Hosting/Storage, ou releases do GitHub que o `release-packages.yml` já alimenta, ou outro) | Interface configurável (3.5). Manifesto estático pequeno no site do dono (Hosting serve arquivos estáticos); pacotes onde for mais barato, pois o manifesto os fixa por sha256 e tamanho. Nada de SDK do fornecedor no app, só HTTPS GET. DESCONHECIDO: limites de tamanho/banda e estabilidade de URL do Storage; pesquisar (researcher). |
| Nível padrão da checagem | Desligado até o usuário responder ao aviso de 1a execução (zero tráfego sem consentimento, como pedido: sem telemetria). Alternativa (dono decide): "Avisar" como padrão. |
| Atualização automática: silenciosa ou com clique | Sempre com clique do usuário, só ocioso, sessão salva. "Baixar em segundo plano" é opcional. Instalar sozinho sem clique não será feito sem decisão explícita do dono. |
| Algoritmo/biblioteca de assinatura | Ed25519 + chave pública embutida (2 chaves). Biblioteca: vendorizar uma pequena de licença permissiva ou `libsodium`; licença e tamanho DESCONHECIDOS, conferir. `gpgv` só na imagem (ADR-0044), pois não há no Windows. |
| Guarda da chave privada | Chave offline na máquina do dono; assina só o manifesto, a cada release (CI nunca vê a chave). Alternativa: segredo de CI limitado a tags. Decisão do dono. |
| Instalar .deb: repositório apt assinado ou manifesto + helper | v1: manifesto + helper com `pkexec` (verificação própria, rollback). Repositório apt (dists/pool estáticos) fica como PR futuro se o dono quiser `apt upgrade` convencional; trade-off: apt cuida da assinatura mas o rollback e o gate de gravação ficam fora do app. |
| `Qt6::Network` (e TLS) disponível no .deb, na imagem e no Windows; `libqt6network6` nas dependências do CPack | DESCONHECIDO. Medir: `ldd`/`apt-cache depends` no contêiner de `tools/test-deb-container.sh`. Se faltar, `libcurl` na UI. Entregar ao researcher. |
| polkit presente e usável nos desktops alvo (Ubuntu 24.04 GNOME/KDE) e na sessão kiosk | DESCONHECIDO para a imagem (por isso a imagem usa `sonora-update`, não pkexec). Verificar no Ubuntu. |
| Windows: formato do instalador (NSIS, WiX, MSIX), assinatura de código (SmartScreen), engine Windows ainda "reservado" no ADR-0008 | PR 6 só depois de existir instalador; recomendação: instalador silencioso (`/S`) executado após sair do app, hash+assinatura conferidos antes. Decisão do dono. |
| Imagem: `sonora-update` depende de `/etc/sonora-release` e da chave `sonora-release.gpg` (ADR-0044, "não escritos") e do escritor de `session-open` | O PR 5 só mostra o estado e chama o atualizador; fica parcial até esses itens existirem. Canal imagem nunca usa apt. |
| Idioma da UI e das strings (o dono pediu em português; a UI existente?) | Seguir o idioma do restante da UI; se houver i18n, adicionar o catálogo. DESCONHECIDO, verificar antes da fatia C. |
| Lista de créditos e avisos de terceiros | Gerar de `brain/` e das dependências reais (Qt LGPL, libs de áudio); DESCONHECIDA e completa só após levantamento (tester/researcher). Qt sob LGPL exige aviso e relink: confirmar como o .deb liga Qt. |
| `expires` depende do relógio da máquina (instalações offline sem NTP) | Só avisa, nunca bloqueia leitura da versão atual; DESCONHECIDO o quanto o relógio é errado em estúdios offline. |
| Rede em estúdio sem internet | Checagem falha em silêncio (mensagem no Sobre); nada trava. Offline = `apply --from DIR` na imagem (ADR-0044); no .deb, pacote baixado à mão + "Instalar de arquivo" (fora do escopo desta entrega). |
| Pedidos de usuário para o servidor vazarem versão por UA/ETag | UA fixo e nenhuma consulta (3.6); revisão de código confere. |

Riscos: o helper privilegiado é a maior superfície (por isso refaz a verificação e entra em fatia high/opus); instalar com o app aberto deixa UI e engine em versões diferentes (mitigado por "Instalar e reiniciar" e pelo aviso do Sobre); atualizações trocam BUILD_ID e invalidam cache de plugins (esperado).

## 13. Done =
- [ ] PR de contrato (1) integrado
- [ ] cada fatia integrada na branch de sua feature pelo integrator
- [ ] testes da seção 7 passam (comandos e saída no PR)
- [ ] cenários de QA da seção 8 feitos (5 e 7 marcados como não verificados se faltar hardware)
- [ ] checagens da seção 9 reportadas
- [ ] `tools/pre-pr.sh` limpo; nenhum arquivo > ~500 linhas
