# Tone Match (guitarra)

English, com a parte de linha de comando e de bateria: [tone-match.md](tone-match.md)

Os nomes de menus e botões aparecem em inglês, como na tela.

## O que é

O Tone Match recebe uma gravação de referência e a sua guitarra limpa (DI) e
procura os ajustes dos processadores do próprio Sonora (EQ, saturador, amp,
caixa, EQ) até a DI soar mais perto da referência. O resultado é uma cadeia de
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
| O plug-in Sonora Tone Match carregar esse modelo e tocar | funciona só nos testes do próprio plug-in |
| **Apply** pôr o modelo na sua pista | **ainda não funciona**: o plug-in Sonora Tone Match não está no conjunto instalado |

Ou seja: hoje um ajuste neural pode rodar e ser salvo, mas você não consegue
ouvi-lo na pista pela janela. Use **Native chain instead** para aplicar o
resultado da cadeia.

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

`tonematch --warm-start auto` poderia começar a busca pelo palpite de um
modelo pequeno (ADR-0310). Esse modelo ainda não existe; todo relatório diz
`warm_start: none (no model)` e a busca roda como sempre.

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
