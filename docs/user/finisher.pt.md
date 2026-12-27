# Finisher e Finisher Track

In English: [finisher.md](finisher.md).

> Em substituição (2026-12-27): os dois saem da lista de plugins onde o AS Tonal
> Trim está instalado. Uma sessão que já usa um deles abre e soa como antes. Para trabalho novo use o AS
> Tonal Trim nas pistas e o AS Mastering na Master.

## O que são

O AS Finisher é o último insert da Master. Ele ouve a mix em 24 bandas e
a mantém em um alvo: o equilíbrio tonal, os agudos quando a mix está
abafada, a largura do lateral (Side) contra o Mid por banda, o balanço L/R e
os picos que ficam acima do programa. O AS Track Finisher é o mesmo
motor para um instrumento, na pista dele, com um perfil por instrumento.

Os dois são DSP adaptativo construído sobre os blocos do Tonal Trim
(ADR-0333), não um modelo aprendido. Toda correção é decidida só a partir da
entrada, então nada oscila, e toda correção tem um teto. O que passa do teto
não é corrigido com mais força: vira uma dica dizendo o que arrumar na mix.

## Como usar

1. Coloque o **Finisher** no último slot de insert da Master, depois do
   limiter. Escolha o **Profile** mais próximo da música (Balanced na
   dúvida).
2. Toque o trecho mais forte por dez segundos: as correções assentam em
   cerca de três.
3. Compare com **A/B** (bypass). **Level match** vem ligado: a saída
   mantém o volume da entrada, então o lado mais alto não ganha a
   comparação. (O A/B match, abaixo, é um segundo igualador, manual, para o
   botão A/B.)
4. Leia os medidores: *Muffled / open* abaixo de zero quer dizer que falta
   agudo em relação ao perfil; *at range N/24* diz quantas bandas estão no
   Range, onde a mix pede mais do que o Finisher dá; as duas barras de
   redução de ganho são o compressor (COMP) e o teto (CEIL), nunca somadas.
5. Abra as **Dicas do Finisher** (a pílula no canto inferior direito).
   Corrija na mix o que ela lista, o mais urgente primeiro, em vez de subir
   Amount ou Range. **Mostrar** leva à pista e ao plug-in de que a dica fala.
6. Para dicas por instrumento, coloque o **Finisher Track** nas pistas que
   importam (baixo, voz principal, guitarras, bus da bateria) com o perfil
   do instrumento. As dicas passam a dizer qual pista causa o problema.
7. Deixe **Ceiling on** ligado. O Finisher não é o limiter e não deixa a mix
   alta; o teto de true-peak (padrão -1 dBTP) só segura o que as próprias
   correções somam.

## O que cada estágio faz, e o seu teto

| Estágio | Faz | Teto |
|---|---|---|
| Equilíbrio espectral | leva o espectro médio de 3 s ao alvo do perfil | Range, no máximo 6 dB por banda |
| Open | um shelf a partir de 3 kHz (cheio em 8 kHz) quando os agudos ficam abaixo dos médios | o ar do perfil, no máximo 4 dB |
| Width (Finisher) | por banda, leva o Side ao nível Side/Mid do perfil | 3 dB por banda; nunca sobe abaixo de 120 Hz |
| Ambience (Finisher) | sobe o Side acima de 300 Hz, onde ficam a sala e o reverb da mix | 2 dB |
| Balance (Finisher) | recentra uma mix que pende para um lado | 3 dB, divididos entre os canais |
| Dynamics | compressor de cola: segura picos acima do nível de 3 s do próprio programa; o detector não ouve abaixo de 80 Hz e fica parado abaixo de -60 dBFS | o do perfil, no máximo 6 dB |
| Level match | um ganho depois da cadeia que mantém a saída tão alta quanto a entrada (BS.1770 de curto prazo, ponderação K, 3 s) | no máximo 1 dB por segundo, +-6 dB |
| Ceiling (Finisher) | rede de segurança com look-ahead, true-peak (4x sobreamostrado), o último estágio, depois de tudo | o controle True-peak ceiling |

Equilíbrio espectral, Open e Width terminam em um único filtro de fase
linear: a fase não muda e L e R nunca se deslocam um contra o outro.

### Ambience não adiciona reverb

Ambience sobe o que já existe no lateral da sua mix acima de 300 Hz: as
salas, os reverbs e os retornos estéreo que você pôs lá. Ele não gera
reverberação, e não vai gerar no último insert de uma master: um reverb ali
coloca todos os instrumentos de uma mix pronta em uma sala nova, embola o
grave e não pode ser desfeito depois. Se a mix está seca, adicione reverb em
um send na mix (AS Reverb), onde cada fonte recebe a sua dose; depois
use Ambience para o toque final. Em uma mix mono Ambience não faz nada,
porque não há lateral para subir.

## Controles

| Controle | Faixa | Padrão | Faz |
|---|---|---|---|
| Amount | 0 a 100 % | 60 | escala a correção espectral |
| Range | 0,5 a 6 dB | 4 | o teto da correção espectral de qualquer banda |
| Speed | 0,5 a 4x | 1 | divide as constantes de tempo |
| Low limit, High limit | 30 Hz a 16 kHz | 30 / 16000 | bandas fora ficam intocadas (o perfil também tem limites) |
| Open | 0 a 100 % | 50 | quanto ar uma fonte abafada recebe |
| Dynamics | 0 a 100 % | 30 | escala a razão de compressão do perfil |
| A/B match | off, on | off | no A/B, iguala o nível processado ao original pela potência média (comparação de um clique; o Level match é o contínuo) |
| Level match | off, on | on (off num estado salvo antes dele existir) | mantém o volume BS.1770 da saída no da entrada |
| Target | Profile, File | Profile | File: o alvo espectral é o arquivo de alvo carregado |
| Profile | veja abaixo | primeiro | o que "equilibrado" significa para este programa ou instrumento |
| Width | 0 a 100 % | 50 | só no Finisher |
| Ambience | 0 a 100 % | 0 | só no Finisher |
| Balance | 0 a 100 % | 100 | só no Finisher |
| Ceiling on, True-peak ceiling | on/off, -3 a 0 dBTP | on, -1,0 | só no Finisher. O antigo controle Ceiling, de pico de amostra, está aposentado e não é mais lido |
| Quality | Live, High | Live | só no Finisher; vale quando o motor prepara o insert de novo |
| A/B (bypass) | | | processado contra original, com latência compensada |

Todas as quantidades em 0 (e o teto desligado) dão a entrada, atrasada pela
latência; o Level match então lê 0 dB e não faz nada.

## Perfis

Os perfis são arquivos de dados compilados nos plug-ins
(`plugins/native/finisher/data/profiles_master.json`, `profiles_track.json`):
um alvo espectral relativo ao ruído rosa, um alvo Side/Mid, limites de
banda, o teto de ar e a lei do compressor. Cada um diz a sua fonte.

- **Finisher**: Balanced, Warm, Bright, Acoustic, Electronic, Rock. Cada
  um cai abaixo do ruído rosa a partir de 100 Hz com a sua inclinação (dB por
  oitava de 100 Hz a 10 kHz, re rosa): Balanced -2,0, Rock -2,4, Bright -1,3,
  Acoustic -3,9, Warm -3,2, Electronic -1,6. Vêm de um corpus de 102 faixas
  Creative Commons medidas nas bandas do próprio Finisher, movidas na direção
  da metade mais alta (`brain/research/modern-master-spectral-targets.md`);
  a confiança é média em Balanced, Rock e Bright e baixa nos outros três, e
  uma referência sua (o arquivo de alvo) é melhor quando você a tem. O
  contorno mantém a forma de Pestana, Ma, Reiss, Barbosa e Black, "Spectral
  characteristics of popular commercial recordings 1950-2010" (AES 135th
  Convention, 2013): mais inclinado acima de 4 kHz, corte de graves perto de
  60 Hz; acima de 8 kHz não foi reajustado (o corpus é MP3). Um teste
  reconstrói o contorno do Balanced como ruído e verifica que o Finisher o
  deixa em paz. Os pontos de grave, os alvos de largura e as leis do
  compressor são nossos, e os seis diferem entre si em pelo menos 0,5 dB rms
  de forma (um teste garante).
- **Finisher Track**: Vocal, Electric guitar, Acoustic guitar, Bass, Drums,
  Keys, Strings and pads. Essas curvas são formas iniciais nossas, não
  tiradas de dados publicados; só os limites de banda são verificados
  (contêm as fundamentais de cada instrumento).

O slot de arquivo de alvo aceita o mesmo JSON do Tonal Trim (`{"bands_hz":
[...], "db": [...]}`), que o Master Assistant e a análise de referência
escrevem: use quando quiser a sua própria referência em vez de um perfil.

## Dicas: o que significam

As dicas são lidas dos medidores e curvas que cada Finisher publica, duas
vezes por segundo, e nunca mudam a mix sozinhas. Cada uma diz quem, onde e,
quando faz sentido, cerca de quantos dB.

| Dica | Significa | Faça |
|---|---|---|
| *X domina 60–150 Hz: reduza cerca de N dB* | a mix tem excesso ali e a pista X mostra o mesmo excesso contra o próprio perfil | corte X ali, ou abaixe a pista |
| *O grave está pesado demais* (sem pista) | há excesso ali e nenhuma pista com Finisher Track o explica | olhe baixo e bumbo; ponha Finisher Track neles para saber qual |
| *X está embolando em 180–450 Hz*, *X está áspero em 2–5 kHz* | excesso na região de embolo ou de aspereza | corte X ali |
| *X está abafado acima de 4 kHz: abra cerca de N dB* | falta agudo em X contra o perfil | abra X; enquanto isso o Finisher soma ar |
| *X está magro / falta presença* | falta uma região | some em X |
| *A mix está estreita / larga demais* | o lateral está muito abaixo, ou perto, do Mid | abra o pan, as dobras ou os retornos estéreo; ou confira em mono e traga o centro |
| *A mix pende para a esquerda / direita em N dB* | um canal está mais alto em 3 s | mova algo no pan ou iguale os lados |
| *Os picos estão muito acima do programa* | o compressor sozinho está segurando 60 % da maior redução que um perfil do Finisher pode pedir (2,4 dB) ou mais | comprima as pistas com pico, não a master |
| *O Finisher está no limite em N % das bandas* | a mix está longe do perfil | corrija a mix, ou escolha o perfil certo |
| *X está muito irregular*, *X está longe do perfil* | o compressor da pista (3,6 dB ou mais) ou a correção está trabalhando muito | comprima ou automatize X; confira o perfil |

Uma dica fica três segundos depois que a causa some, para a lista não
piscar. Sem Finisher na Master, aparecem só as dicas das pistas. O idioma
segue o do sistema (português ou inglês).

## Latência

Exata e informada ao motor, então a compensação de atraso é precisa à
amostra. Em 48 kHz: Finisher Track 256 amostras; Finisher 736 em Live (as
640 do filtro, 72 de look-ahead do teto e 24 do detector de true-peak) e
1376 em High. Quality muda a latência, por isso só vale na próxima
preparação, nunca tocando.

## Medidores e curvas

Quatro curvas de 24 pontos (aplicado no Mid; medido menos alvo; aplicado no
Side; o alvo) e oito medidores: redução de ganho do compressor (COMP),
entrada, saída, balanço L/R, largura (Side/Mid), abafado/aberto, redução de
ganho do teto (CEIL) e RMS da correção. COMP e CEIL são coisas diferentes e
aparecem como duas barras lado a lado, nunca somadas, cada uma na sua
escala de 0 a 12 dB. A parte das bandas no teto do Range não é um medidor:
o painel conta a partir da curva aplicada e do Range e mostra "at range
N/24". Conta a curva que o filtro realmente aplica, com a elevação do
Open, então uma banda que o Open tira do seu corte deixa de contar (versões
anteriores contavam só a correção espectral). O painel genérico e o de trim os desenham; o faceplate de rack tem
as duas barras e o teto em dBTP.

## Limites

- **Não foi julgado de ouvido.** Tudo o que está aqui foi medido em sinais
  sintéticos. Que uma mix levada a um perfil *soe* bem, que os padrões de
  Amount e Open sejam de bom gosto, que o compressor seja transparente em
  programa real: só ouvindo, e ninguém ouviu ainda.
- As inclinações da master vêm de um corpus pequeno de faixas de licença livre
  (102, MP3, mais baixas que masters comerciais), movidas na direção da metade
  mais alta; a incerteza é de cerca de 0,5 dB/oitava e os valores de Warm,
  Acoustic e Electronic são julgamentos (confiança baixa). Acima de 8 kHz o
  contorno é a forma publicada mais antiga, sem reajuste. Escolha outro
  perfil, ou carregue a sua referência como arquivo de alvo, quando o
  resultado não for o que você quer; referências sem perda do dono
  reajustariam estes valores.
- Os perfis de instrumento são formas iniciais, não medições.
- Quanto ele move a mix: um erro tonal estável é corrigido em Amount vezes
  o peso tonal do perfil (0,75 a 0,9), dentro do Range. No padrão de 60 %
  isso é cerca de metade do erro; em 100 %, cerca de quatro quintos. Num
  bounce nosso o erro residual contra o perfil caiu de 26 a 48 % no padrão,
  conforme o perfil.
- Ele não deixa a mix alta. Use o limiter antes dele. Ele mantém o volume
  que recebeu (Level match) e segura o true peak; não persegue um alvo de
  LUFS (isso é do limiter e do Master Assistant, ADR-0172, ADR-0318).
- O teto é uma rede de segurança de true-peak (4x sobreamostrado, com
  refinamento senoidal de cada pico), medido a menos de 0,1 dB de um
  medidor de referência 16x em ruído e num seno fs/4 a 45 graus. Não é um
  limiter de masterização: uma mix que pede mais que alguns dB dele deve ser
  limitada antes.
- Ambience não adiciona reverb (acima).
- O Finisher Track analisa a soma dos dois canais: conteúdo que só existe
  fora de fase entre L e R não é visto.
- As dicas só nomeiam uma pista quando ela tem um Finisher Track.
