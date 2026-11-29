# Sonora Tube Drive (neural)

English: [sonora-tube-drive-neural.md](sonora-tube-drive-neural.md)

Os nomes de menus e botões aparecem em inglês, como na tela.

## O que é

Um plug-in de drive cujo som vem de uma rede neural pequena. Nós mesmos
treinamos a rede no nosso próprio estágio valvulado (o Sonora Tube Drive com
Drive em +12 dB), usando só sinais gerados por nós (ADR-0322). A rede fica
dentro do plug-in: não há arquivo de modelo para instalar, baixar ou escolher.

É o primeiro plug-in neural que você pode pôr em uma pista. Ele tem um som
fixo. Para um drive que você molda (Drive, Quality, ruído, hum, transformador),
use o **Sonora Tube Drive**, que é o modelo de circuito de onde a rede aprendeu.

## Como usar

1. Abra o **Mix**.
2. Clique em um slot de insert vazio da pista.
3. Escolha **Sonora Tube Drive (neural)** na lista de plug-ins (categoria
   Distortion). Em pista mono a lista oferece a versão mono.
4. Toque. O painel mostra três controles e três medidores.

Não precisa de mais nada. Funciona sem internet.

## Controles

| Controle | Faixa | O que faz |
|---|---|---|
| **Input** | -24 a +12 dB, padrão 0 | Nível que entra na rede. É o único controle de drive: mais nível, mais distorção. |
| **Output** | -24 a +12 dB, padrão 0 | Nível depois da rede. |
| **Mix** | 0 a 100 %, padrão 100 | Som limpo contra som com drive. O limpo é atrasado para ficar em tempo. |
| Bypass | ligado / desligado | Passa a entrada, atrasada pela latência do plug-in. |

Medidores: **Input**, **Output** e **Model loaded**. Model loaded marca 1
quando a rede é o que você ouve, e 0 quando ela não conseguiu iniciar nesta
máquina (veja abaixo).

## Quando "Model loaded" marca 0

Ao iniciar, o plug-in mede o tempo da rede na sua máquina. Se um bloco de 128
amostras leva mais de 250 microssegundos (em 99,9 % dos blocos) ou 500
microssegundos no pior caso, a rede é recusada, porque poderia causar falhas
de áudio durante a gravação. O plug-in então passa o seu sinal sem alterar.
Ele nunca fica mudo.

O que fazer: feche outros programas pesados, depois pare e inicie a reprodução
(ou reabra a sessão). O plug-in tenta de novo sempre que o motor o reinicia.

## CPU e latência

- CPU: medido na máquina de desenvolvimento (i7-11800H) com blocos de 128
  amostras a 48 kHz, estéreo: cerca de 61 microssegundos por bloco para o
  plug-in inteiro, contra um limite de 250. Uma instância por pista é
  tranquilo; muitas instâncias somam.
- Latência: 0 amostras a 48 kHz. Em qualquer outra taxa de sessão o plug-in
  converte para 48 kHz e volta, o que soma um atraso fixo (90 amostras a
  44,1 kHz, 178 amostras a 96 kHz). O Sonora compensa esse atraso.

## Limites

- Um som só. A rede aprendeu uma posição de Drive; não há controle de Drive,
  de timbre ou de Quality, e não há modo Live nem Eco. (Eco é do Tone Match.)
- Mono por dentro. Uma entrada estéreo é somada em um sinal, recebe o drive
  uma vez e sai igual nos dois lados. Não use em um bus estéreo se você
  precisa da imagem estéreo.
- Entrada acima de 0 dBFS na rede está fora do que ela treinou. Continua
  funcionando, mas deixa de ser uma cópia medida do estágio valvulado.
- Ela segue o nosso estágio valvulado de perto, não exatamente: razão
  erro/sinal de 0,0032 e distorção harmônica dentro de 0,9 dB em sinais que
  ela nunca viu (ADR-0322).

## O que ele não faz

- Não é cópia de nenhum equipamento nem de plug-in de outro fabricante.
- Não carrega outras capturas. Para importar os seus arquivos `.nam`, veja
  [Biblioteca de tons compartilhada](tone-library.pt.md).
- Não aprende com o seu áudio e não envia nada para lugar nenhum.

## Licença do modelo

A rede foi treinada por nós, no nosso próprio processador, com sinais gerados,
então não carrega licença de terceiros. O cartão dela é
`brain/models/sonora-tube-drive.md`. Veja [Licenças de modelos](model-licences.md).
