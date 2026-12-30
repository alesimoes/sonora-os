# Tone Match (guitarra)

English, com a parte de linha de comando e de bateria: [tone-match.md](tone-match.md)

Os nomes de menus e botões aparecem em inglês, como na tela.

## O que é

O Tone Match recebe uma gravação de referência e a sua guitarra limpa (DI) e
procura os ajustes dos processadores do próprio Sonora (EQ, saturador, AS Amp como amplificador, AS Amp com Head
desligado como caixa, EQ) até a DI soar mais perto da referência. O resultado é uma cadeia de
inserts comuns, com valores visíveis. Roda nesta máquina, sem internet
(ADR-0309).

## Na janela (cadeia nativa)

Abra pelo menu de insert de uma pista no Mix: **Tone Match...**

1. Escolha ou solte o arquivo de referência. Marque de 5 a 30 segundos onde a
   guitarra aparece ("Suggest 20 s", depois "Use region").
2. Escolha a DI ("Choose DI file..."), com pelo menos 2 segundos.
3. Se a guitarra está no meio de uma mixagem, marque "Guitar in a mix" e
   escolha HPSS (local).
4. Aperte **Match**. Cinco medidores mostram WITHIN, CLOSE ou BEYOND.
5. **Apply** põe os inserts na pista em um único passo de desfazer.

O botão **?** no alto da janela explica isso e o fluxo neural.

## Ajuste neural (bloco MODE)

Verificado em 2026-11-29. O que funciona e o que não funciona, em ordem:

| Etapa | Estado |
|---|---|
| Bloco MODE, Match, progresso, RESULT, abas Library e Tone | pronto, testado com um treinador simulado |
| `sonora-analyze tonematch-neural` | roda; precisa do treinador (abaixo) |
| Modelo aprovado salvo na sessão (`assets/tonematch/<sha256>.nam` e `.card.json`) | funciona |
| O plug-in AS Tone Match (LV2 e VST3) carregar esse modelo e tocar | funciona; testado no host de plug-ins do Sonora |
| **Apply** pôr o modelo na sua pista | pronto e testado por partes (abaixo); ainda não conferido de ouvido no aplicativo rodando |

Ou seja: agora o ajuste neural pode ser aplicado pela janela. "Testado por
partes" quer dizer: os passos da janela são testados contra um motor simulado,
e o plug-in é testado no host de plug-ins de verdade (o modelo carrega, toca,
é salvo com a sessão e toca igual depois de reabrir). Ninguém ainda rodou o
caminho inteiro no aplicativo e ouviu. Se o Apply falhar, o aviso na tela diz
o motivo; **Native chain instead** continua aplicando o resultado da cadeia.

### Apply

1. Pare o transporte. Um modelo não pode ser carregado durante uma gravação.
2. Clique em **Apply**. O Sonora adiciona um insert, **AS Tone Match**,
   com os dez valores da aba Tone. É um único passo de desfazer.
3. Assim que o insert estiver rodando, o Sonora carrega nele o modelo
   ajustado. Você não faz nada; costuma levar menos de um segundo.
4. O Sonora guarda uma cópia do modelo na pasta `Plugin Files` da sessão, para
   a sessão tocar também em outra máquina.

Se o modelo não puder ser carregado, um aviso fica na tela. Ele começa com
"The model was not loaded into Tone Match:" e traz o motivo. O insert continua
na pista e deixa o sinal passar sem alteração, nunca silêncio.

| O aviso diz | O que fazer |
|---|---|
| plugin.files is not offered | O motor é mais antigo que a janela. Atualize o Sonora e clique em Apply de novo. |
| the plug-in is not running | O insert caiu ou o plug-in não está instalado. Confira o slot do insert, depois desfaça e aplique de novo. |
| stop the take first | Pare a gravação, depois desfaça e aplique de novo. |
| over the class E budget | O modelo é pesado demais para esta máquina em tempo real. Ajuste de novo com **Fast**, ou use **Native chain instead**. |

Em todos os casos o modelo ajustado continua na pasta da sessão
(`assets/tonematch`), e Desfazer remove o insert.

A cópia em `Plugin Files` guarda três arquivos: o modelo, o cartão dele e a
variante Eco. Assim, depois de reabrir a sessão, ou de abri-la numa máquina
mais lenta, o plugin continua caindo para o Eco sozinho quando o modelo
completo é pesado demais.

### O que é preciso antes (uma vez por máquina)

O treinador não vem no pacote instalado (precisa do PyTorch, cerca de 3 GB).
Ele roda a partir do código-fonte do Sonora:

1. `tools/train.sh setup` (baixa cerca de 3 GB em `training/.venv`).
2. Compile o `neural-render` (`tools/micro-build.sh`), depois rode
   `tools/train.sh library build` para criar os modelos de base.
3. Inicie o Sonora com `SONORA_TRAIN_SH` apontando para o caminho completo de
   `tools/train.sh`.

Sem o passo 1 ou o 3 a janela diz "Fit failed: the trainer is not installed on
this machine" e cita esses passos. O ajuste roda na CPU. Nenhum modelo
treinado de Tone Match vem com o Sonora, e não há nenhum no repositório.

### Na janela

1. Escolha referência, região e DI como acima.
2. Em **MODE** escolha um:
   - **Paired capture**: informe também "Dry of the same take"
     (**Choose file...**). Chega até Exact capture.
   - **Isolated stem**: a referência é uma guitarra sozinha. Até Matched.
   - **Mix**: a referência é uma mixagem completa. Até Approximate.
3. **Budget**: **Fast** ou **Best**. "Stop when good enough" encerra antes.
4. Aperte **Match** (**Start on CPU** quando a janela pedir confirmação).
   **Cancel** para; **Keep best so far** guarda o melhor modelo, se algum
   superou a cadeia.
5. **RESULT** diz "Kept: neural model" ou "Kept: native chain". A rede só fica
   quando mede melhor que a cadeia. Nunca fica pior.

### Live e Eco

O controle **Model** do plug-in tem três posições: **auto**, **model** e
**eco**. O modelo completo dá o melhor som. O Eco é uma rede menor, criada no
mesmo ajuste, para a máquina em que o completo é pesado demais para tempo
real. Em auto, o plug-in mede o modelo completo ao carregar e cai sozinho para
o Eco; se nenhum cabe, o sinal passa direto e o status diz o motivo. Não existe
uma chave "Live" separada: auto é o modo para gravar.

### Warm start (inativo)

O `tonematch --warm-start auto` pode começar a busca da cadeia pelo palpite de
um modelo pequeno (ADR-0310). Nenhum modelo desses acompanha o Sonora: todo
relatório diz `warm_start: none (no model)`, e a busca roda como sempre rodou.

Verificado em 2026-11-29. O que existe e o que falta:

| Parte | Estado |
|---|---|
| `--warm-start auto` como padrão, e a linha do relatório | funciona |
| ONNX Runtime no build do aplicativo (`tools/build.sh`) | ligado |
| O programa que treina o modelo pequeno (`tools/train.sh predictor`) | escrito; roda a partir do código-fonte do Sonora |
| Um modelo treinado na lista de modelos | **nenhum**: o que treinamos não passou no teste |

Um modelo só entra depois que uma medição mostra que ele economiza pelo menos
30 % do trabalho da busca e nunca termina com resultado pior (ADR-0310).
Treinamos um com sons feitos pelos próprios plugins do Sonora e medimos em 150
buscas. Por essa regra ele economizou 0 %, então não entrou. Em nenhuma busca
ele piorou o resultado. Os números estão em
`brain/research/2026-11-29-tone-predictor-gate.md`.

Para você nada muda: quem decide o resultado é a busca, com ou sem modelo.

### Licença de um modelo ajustado

O cartão do modelo registra como ele foi feito. Ele é marcado como pessoal,
não comercial, e a janela mostra **NC model**, quando um modelo de separação
não comercial ou pesos de base não comerciais participaram do ajuste. O rótulo
não fala da gravação de referência: se você pode imitar ou publicar um timbre
tirado do disco de outra pessoa, cabe a você conferir. O Sonora não guarda o
áudio da referência, só o sha256. Veja [Licenças de modelos](model-licences.md).

## O que ele não faz

- Não usa nome de artista, marca ou produto. Não "vira" um timbre com nome.
- Não reproduz o bus de mixagem, a sala, a mistura de microfones, a guitarra,
  as cordas nem as suas mãos.
- Não mexe em outras pistas.
