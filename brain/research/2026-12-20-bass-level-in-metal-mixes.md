# Nível e lugar do baixo numa mix de metal moderno (2026-12-20)

Status: pesquisa de fontes publicadas. Nada foi medido aqui além dos números
do próprio dono (seção "Nossa situação"). Cada afirmação traz a fonte; as
etiquetas são (A) fato com fonte, (B) regra de bolso de um autor,
(C) opinião de fórum/blog de marketing.

## Resultado em uma frase

Nenhuma fonte encontrada dá um número de dB para "baixo relativo às
guitarras". O consenso é qualitativo: em metal o baixo é fácil de enterrar,
a energia grave fica no bumbo e no sub, e o baixo "aparece" por harmônicos de
médio (200 Hz a 5 kHz) criados por distorção paralela/amp sim, não por nível
de fundamental. Um baixo sem quase nada acima de 160 Hz e 11 LU abaixo das
guitarras está fora do que os autores descrevem como alvo.

## Nossa situação (pergunta, não fato de fonte)

Stem do baixo -22,4 LUFS; guitarras -11,3; bateria -15,8; mix -9,9.
Relativo à mix inteira: 60-160 Hz -5 dB; 160-500 Hz -13,5 dB; 0,5-2 kHz
-18,6 dB; 2-6 kHz -33 dB. Sub 20-60 Hz quase só do bumbo.

Ressalva de medição (hipótese, não verificada): se os stems vieram de
separação por IA (ver `2026-12-16-stem-separation-state-of-the-art.md`),
o "stem do baixo" de um disco com guitarras afinadas baixo costuma perder o
médio do baixo para o stem de guitarra, e LUFS de um stem de baixo só com
fundamental subestima o que o ouvinte percebe. Antes de concluir que a mix
original tem baixo fraco, confirmar se o stem é multitrack real ou separado.
LU de stem também não é nível de fader: K-weighting reduz muito abaixo de
~100 Hz, e o baixo tem pouca energia onde o filtro pesa mais.

## 1. O que as fontes dizem

### (A) Fato com fonte, relato de engenheiro/autor sobre o próprio trabalho

- Mark Mynett, "Mixing Metal" (SOS Guide to Extreme Metal Production,
  parte 2), Sound On Sound, dez/2009.
  https://www.soundonsound.com/techniques/mixing-metal
  - "Bass guitar often tends to get overshadowed by the drums and rhythm
    guitars"; "Lack of bass guitar in the mix seems to be the hallmark of
    most amateur metal productions." Sem número de nível.
  - HPF do baixo "usually" em 60 Hz; "avoid boosting anything in the
    20-60 Hz". LPF acima de 7-8 kHz reduz mascaramento.
  - Reforço de 2-3,5 kHz para ataque/definição; correção em 200-450 Hz,
    "where the guitars may be fighting for space".
  - Canal de distorção/amp sim separado, filtrado em ~250-400 Hz (HPF) e
    2-5 kHz (LPF); serve para "get more volume from the bass without it
    sounding inappropriately loud"; o fundo vem das outras fontes do baixo.
  - Não processar bumbo e baixo no mesmo grupo; baixo em fase com o bumbo.
- Mark Mynett, "Making Modern Metal, Part 3", SOS, mar/2018.
  https://www.soundonsound.com/techniques/making-modern-metal-part-3
  Divisão em 3 bandas: DI 96-285 Hz (graves); amp/cab 305-900 Hz (médios);
  DI duplicado 950 Hz-4,5 kHz (definição). Faixa de distorção paralela
  (Ampeg SVT) com EQ gráfico deixando só 600 Hz, 900 Hz e 2 kHz. Corte de
  385 Hz no grupo. Meta: baixo e guitarra "não competem", cada um alto e
  presente. Sem dB baixo/guitarra.
- Mark Mynett, "Making Modern Metal, Part 1", SOS, jan/2018.
  https://www.soundonsound.com/techniques/making-modern-metal-part-1
  Baixo com ênfase nos low-mids que as guitarras em "scoop" deixam
  vagos; o "clank" dos dedos precisa ser contido para o baixo não soar
  "disconnected" do bumbo nem cobrir o ataque das guitarras.
- Mark Mynett, "Masters Of The Art Of Mixing", SOS, ago/2024.
  https://soundonsound.com/techniques/masters-art-mixing
  Oito produtores mixaram o mesmo material. Nolly: boost ~900 Hz e 2 kHz no
  bus do baixo ("clunky clacking character... what really allows it to cut
  through"), e boost de 80 Hz no baixo espelhado com corte nas guitarras.
  Buster Odeholm: baixo todo do DI, grave fortemente distorcido, compressão
  multibanda abaixo de ~120 Hz disparada pelo bumbo. Mike Exeter: prefere
  shelf a HPF e acrescenta sub sintetizado. Ou seja, produtores divergem
  na distorção do grave.
- Mike Senior, "Mixing Bass: How To Craft The Perfect Bottom End", SOS,
  set/2012. https://www.soundonsound.com/techniques/mixing-bass
  Bumbo e baixo dividem a faixa abaixo de 100 Hz e limitam o headroom;
  duck do baixo no bumbo raramente passa de "about 2-3dB per hit". Prefere
  distorção "in parallel" ao insert, com EQ pesada só nas frequências úteis;
  EQ no retorno gira fase, checar polaridade. Compressão multibanda só na
  banda grave (~8:1) para uniformizar notas.
- Mike Senior, "Mix Rescue: Mixing Metal", SOS, jan/2011.
  https://www.soundonsound.com/techniques/mix-rescue-mixing-metal
  Banda achava o baixo "overbearing and rumbly" antes de ele estar audível;
  Senior usou side-chain bumbo->baixo, corte de 3 dB a 130 Hz no bumbo
  (onde bumbo e baixo se acumulam) e notch de 146 Hz nas guitarras.
- Dave Lockwood, "Mixing DI Bass Guitar", SOS, ago/2022.
  https://www.soundonsound.com/techniques/mixing-di-bass-guitar
  Distorção só em paralelo, HPF ~100 Hz antes e LPF 2 kHz depois; split
  graves <300 Hz / agudos >400 Hz (24 dB/oit); +4 dB larga em 100-120 Hz;
  corte amplo em 500 Hz e ~1 kHz; +3 dB em 4-5 kHz. Teste final: o grupo
  do baixo costuma ficar ~1 dB abaixo de unity numa fader temporária. Não é
  metal e não relativo às guitarras.
- Nail The Mix (equipe), "Mixing Lamb Of God: How to Balance Bass and Keep
  Your Guitars Wide", 29/05/2025. https://www.nailthemix.com/?p=9166
  Baixo mono único (Machine, mix de Lamb of God, segundo o artigo): subir
  até o médio do baixo "cutting through and supporting the guitars" e
  "pull back right before it starts to audibly narrow the mix"; Machine
  adverte que mixers de metal "instinctively under-mix the bass" para
  proteger a largura das guitarras. Sem números.
- Nail The Mix (equipe), "The Andy Sneap Sound", 06/08/2025.
  https://www.nailthemix.com/?p=11586
  Baixo "fill the gap between the kick drum and the guitars", DI limpo para
  fundação mais amp/plugin distorcido (SansAmp) para harmônicos de médio.
  Sem números. Artigo de terceiros resumindo, não entrevista direta.
- Jens Bogren, entrevista no Gearspace (403 ao tentar abrir, só vi o
  resumo da busca): distorce o baixo, geralmente com SansAmp, e confere o
  grave em mono. https://gearspace.com/board/interviews/1414494-interview-jens-bogren.html
  (não verificado por leitura direta).
- Joe Barresi via iZotope, "How to Mix Metal Sessions" (resumo de busca; a
  página redirecionou para 404, não verificado): guitarras afinadas baixo
  cobrem boa parte do grave e o baixo precisa "growl" para dar presença
  central. https://izotope.com/community/blog/mixing-metal-sessions
- Andrew Scheps via Puremix/Production Expert (resumo de busca; não é
  sobre baixo de metal): usa rotação de fase ao misturar baixo processado
  com o limpo; SansAmp em paralelo causa problema de fase. Não há fonte
  verificada de nível de baixo de Scheps.
  https://www.production-expert.com/home-page/2018/03/08/distortion-techniques-with-andrew-scheps

### (B) Regra de bolso (um autor, sem número de nível)

- Nail The Mix, "Handling Different Types of Bass in Your Metal Mix",
  27/06/2025. https://www.nailthemix.com/different-types-of-bass
  Camada limpa filtrada acima de 200-300 Hz; camada "grit" com HPF até
  200-250 Hz; sub senoidal LPF 80-100 Hz; multibanda: comprimir só <100 Hz e
  tratar 800 Hz-2 kHz separado para o "clank". Nível por ouvido: fundação
  primeiro, subir a camada grit até o baixo ficar audível em caixa de
  notebook. Artigo de marketing de curso; usar como regra de bolso.
- Nail The Mix, cadeia de Of Mice & Men (Aaron Pauley), 30/05/2025.
  https://nailthemix.com/omam-bass-tone-aaron-pauley-mix
  Sub paralelo: duplicar, filtrar tudo menos o fundamental, comprimir
  quase até distorcer, misturar por baixo até presente sem "boomy".
  Corte em ~200 Hz ("wonk"). Sem dB.
- Bobby Owsinski ("Mixing Engineer's Handbook", gráfico de "magic
  frequencies"): não consegui acessar o conteúdo do gráfico; a busca não
  confirmou 40-80 Hz/700 Hz/1 kHz do baixo. Não usar o livro como fonte
  aqui. https://bobbyowsinskiblog.com/magic-frequencies/
- Mike Senior, "Mixing Secrets for the Small Studio" (2011, cap. 3 sobre
  grave): o PDF de amostra existe
  (https://docs.cambridge-mt.com/MSFTSS/MixingSecretsForTheSmallStudio_MikeSenior_Chapter3.pdf)
  mas não o li; os pontos de Senior acima vêm dos artigos da SOS.

### (C) Opinião de fórum / texto sem rigor

- Gearspace: "o baixo é basicamente outra guitarra em metal"
  (https://gearspace.com/threads/metal-mix.375882/, resumo de busca).
- Seymour Duncan forum: guitarras em mix de metal "não são tão altas
  quanto você pensa"; bumbo e baixo sustentam o corpo percebido da guitarra
  (resumo de busca). https://forum.seymourduncan.com/threads/the-importance-of-cutting-through-a-mix.311282/page-3

## 2. Não encontrado

- Nenhum valor em dB ou LU de baixo vs guitarras ou vs bumbo, de autor ou
  de engenheiro de Slipknot, Gojira, Meshuggah, Architects ou BMTH.
  Buscas por Greg Fidelman, Dave Fortman, Colin Richardson (Slipknot) e
  Joe Duplantier / Andy Wallace (Gojira) só trouxeram conversa sobre o
  instrumento (Mario Duplantier diz que Wallace buscou "very organic bass"
  no Fortitude, Mixdown, https://mixdownmag.com.au/?p=55268), não sobre
  nível de mix.
- Nenhuma análise espectral publicada de álbuns de metal com proporção
  baixo/guitarra. Pergunta aberta; só medindo multitracks reais (ex.: os da
  Cambridge-MT ou Mixing Secrets, se houver metal) ou stems oficiais.
- Joey Sturgis, Josh Wilbur, Terry Date, Fredrik Nordström, Rich Costey,
  Mixerman: nada citável sobre baixo achado nesta rodada.

## 3. Consenso e divergência

Consenso (várias fontes independentes):
- O baixo some em metal: sobrecarregado por bateria e guitarras (Mynett
  2009; Machine/NTM 2025; Senior 2011 relata o inverso de "rumbly" sem
  audibilidade da nota).
- O baixo ouvido é a camada de médio/distorção, não o fundamental: Sneap,
  Bogren, Nolly, Mynett, Senior, Lockwood. Faixas citadas para essa camada:
  200-250 Hz até 2-5 kHz, picos úteis em 600 Hz, 900 Hz, 2 kHz.
- Distorção em paralelo, com a camada filtrada (HPF 100-300 Hz) para não
  sujar o grave: Senior, Lockwood, Mynett, Scheps, NTM.
- O sub 20-60 Hz é dividido com o bumbo; não reforçar o baixo ali (Mynett:
  não aumentar 20-60 Hz; Senior: dividir headroom, duck 2-3 dB).
- Bumbo e baixo disputam 100-150 Hz: corte no bumbo ou side-chain
  (Senior 2011; Mynett 2009).
- Baixo mono e centrado (Machine; Bogren checa mono).
- Ajustar o nível com a banda inteira tocando, em contexto, não solo.

Divergência:
- Distorção no grave: maioria deixa o grave limpo e distorce só médio
  (resumo SOS dos produtores); Odeholm distorce forte inclusive o grave.
- HPF vs shelf: Mynett usa HPF ~60 Hz; Exeter evita HPF.
- Baixo com camadas (DI + amp + grit; Mynett, NTM) vs baixo mono simples,
  sem camadas (Machine/Lamb of God).
- Quanto subir: nenhum número; o limite citado é "antes de estreitar a mix"
  (Machine) e "mais grave demais destrói mais que de menos" (SOS).

## 4. Conclusão aplicada

- Dentro do normal? Baixo discreto em metal é comum, até relatado como
  vício ("under-mix"). Mas o que os autores tratam como discreto é o
  fundamental perto do bumbo, com o médio da distorção presente. No nosso
  caso o médio é o que falta: 160-500 Hz a -13,5 dB, 0,5-2 kHz a -18,6 dB e
  2-6 kHz a -33 dB relativos à mix, e o baixo 11 LU abaixo das guitarras.
  Essa distribuição indica baixo quase só de fundamental; nenhuma fonte a
  descreve como alvo. Veredito: provavelmente abaixo do normal em médio;
  o nível relativo exato não tem referência publicada (ver seção 2).
- O que os autores sugeririam, em ordem:
  1. Confirmar se o stem é real (ressalva acima).
  2. Se faltar médio: faixa paralela de distorção (amp sim) a partir do DI,
     HPF ~200-300 Hz, LPF 2-5 kHz, EQ pontual em ~600-900 Hz e ~2 kHz
     (Mynett 2018; Nolly 2024), misturada até o baixo ser audível em caixa
     pequena, parando "antes de estreitar a mix" (Machine 2025).
  3. Manter o grave (fundamental 60-160 Hz, já forte aqui) limpo e
     compartilhar com o bumbo por side-chain 2-3 dB (Senior 2012).
  4. Dar ao baixo o espaço de 200-500 Hz tirando das guitarras (corte
     espelhado; Nolly) em vez de só subir o baixo.
- Ordem de grandeza de ajuste: nenhuma fonte dá. Nail The Mix diz que
  1-2 dB já mudam muito a percepção (resumo de busca; texto de marketing).
  Qualquer "subir X dB" proposto sem alvo medido seria invenção; o alvo
  deve ser um disco de referência medido com o mesmo método (mesmas
  bandas, mesma separação de stems).

## Próximos passos possíveis (abertos)

- Medir as mesmas bandas e LU em multitracks de metal com baixo real
  (stems oficiais) para ter uma referência numérica própria.
- Ler diretamente: cap. 3 de Senior (PDF), Gearspace Bogren (403 aqui),
  Mynett, "Metal Music Manual" (2017, Focal Press; não lido).
