# Biblioteca de tons compartilhada

English: [tone-library.md](tone-library.md)

## O que é

Um lugar único por usuário, nesta máquina, para capturas de amplificador
(`.nam`) e respostas ao impulso de caixa (`.wav`) que você trouxe de fora do
Sonora. Você importa o arquivo uma vez e ele fica disponível para qualquer
sessão e qualquer pista. O mesmo arquivo nunca é guardado duas vezes.

## O que funciona hoje

Verificado em 2026-11-29.

| Parte | Estado |
|---|---|
| Pasta da biblioteca, importar, validar, listar, buscar, renomear, remover | funciona, pelo terminal (`sonora-tonelib`) |
| **Import...**, **Import folder...** e arrastar e soltar na aba Library do Tone Match, com licença e origem | pronto e testado automaticamente; ainda não conferido na tela por uma pessoa |
| Buscar, renomear, **Remove** (pergunta antes quando a sessão usa o item) e **Re-link...** na mesma aba | idem |
| Escolher um item da biblioteca no painel do amp ou da caixa | ainda não existe |
| Aviso ao abrir a sessão quando ela cita um arquivo que esta máquina não tem | ainda não existe (o **Re-link...** da aba Library faz isso à mão) |

Ou seja: hoje você monta e organiza a biblioteca pela janela ou pelo terminal,
mas nenhum painel de amp ou de caixa escolhe itens dela ainda.

## Na janela do Tone Match

1. Abra o Tone Match numa pista de guitarra e escolha a aba **Library**. Vá
   até **IMPORTED CAPTURES AND RESPONSES**, no fim.
2. Diga qual é a licença: **Own** (gravação sua), **CC**, **MIT**, **Other**
   ou **Unknown**. Você pode escrever uma nota ("CC BY 4.0") e de onde os
   arquivos vieram. Isso fica gravado em cada item. Se não souber, deixe
   **Unknown**.
3. Traga os arquivos, de um destes três jeitos:
   - **Import...**: escolha um ou vários arquivos `.nam` e `.wav`.
   - **Import folder...**: escolha uma pasta; todo `.nam` e `.wav` dela e das
     subpastas é importado.
   - Solte arquivos ou uma pasta na caixa "Drop .nam and .wav files".
4. Um relatório lista cada arquivo. Um arquivo recusado diz o motivo e o que
   fazer (veja "O que é verificado"). O relatório fica até você clicar em
   **Dismiss**.
5. Abaixo ficam **Amp captures** e **Cabinet responses**. Digite em **Search
   by name** para filtrar. Para renomear, clique no nome, digite e tecle Enter.
6. **Remove** apaga o item. Se um insert da sessão aberta usa o item, o Sonora
   pergunta antes: **Remove** ou **Keep**. A sessão guarda a própria cópia e
   continua tocando aqui.
7. Um item marcado FILE MISSING mostra **Re-link...**. Aponte o arquivo; ele
   só é aceito se for exatamente o mesmo arquivo.

## Onde ficam os arquivos

| Sistema | Pasta |
|---|---|
| Linux | `~/.local/share/sonora/tonematch/library` (ou `$XDG_DATA_HOME/sonora/tonematch/library`) |
| Windows | `%LOCALAPPDATA%\sonora\tonematch\library` (caminho definido; não testado no Windows) |

`SONORA_TONE_LIBRARY_DIR` escolhe outra pasta. `sonora-tonelib where` mostra a
pasta em uso.

Dentro: `nam/<sha256>.nam` e `ir/<sha256>.wav`, cada um com um
`<sha256>.card.json` ao lado. O cartão guarda o nome, a licença e a origem que
você informou, o formato, a taxa de amostragem e o tamanho. O nome fica no
cartão, nunca no nome do arquivo.

## Importar

    sonora-tonelib import --licence cc --licence-text "CC BY 4.0" \
        --origin "https://example.org/pack" minha-captura.nam minha-caixa.wav
    sonora-tonelib import --licence unknown ~/Downloads/pacote-de-ir/

- Passe arquivos, ou uma pasta (todo `.nam` e `.wav` dentro dela é importado).
- `--licence` é um destes: `own` (própria), `cc`, `mit`, `other`, `unknown`
  (desconhecida). `--licence-text` e `--origin` são texto livre. Sem
  `--licence` o item fica marcado como desconhecido.
- `--name` dá nome a um arquivo só. Sem ele vale o nome do arquivo.
- Importar o mesmo arquivo de novo não muda nada e diz "already in the
  library".

## O que é verificado

**Capturas de amp (`.nam`).** O Sonora lê capturas padrão WaveNet e LSTM,
formato de arquivo 0.5.x e 0.6.x. Um arquivo de formato mais novo é recusado
com esta orientação: baixe o mesmo perfil no formato padrão anterior, que os
sites costumam marcar como **A1**. Um arquivo da geração nova (marcado como
**A2**) não carrega. Um arquivo corrompido ou baixado pela metade é recusado
com o aviso para baixar de novo.

**Respostas ao impulso (`.wav`).** WAV simples, PCM ou float. WAV comprimido,
arquivo cortado ou com mais de 30 segundos é recusado. A importação também
avisa o que a caixa fará ao carregar o arquivo:

- usa o primeiro canal de um arquivo estéreo;
- usa o primeiro segundo e suaviza o corte;
- converte o arquivo para a taxa da sessão.

O arquivo em si é guardado sem alteração.

Toda recusa diz a causa e o próximo passo. Nada de um arquivo recusado fica
guardado.

## Listar, buscar, renomear, remover

    sonora-tonelib list
    sonora-tonelib list ir --search 4x12
    sonora-tonelib rename 3fa9c1 "Crunch, captador do braço"
    sonora-tonelib remove 3fa9c1 --yes

As primeiras letras do sha256 bastam quando indicam um item só. `remove` exige
`--yes`, porque a ferramenta de terminal não enxerga quais sessões usam o
item. Um item cujo arquivo sumiu continua na lista, marcado FILE MISSING;
importar o mesmo arquivo de novo o traz de volta.

## Usar um item em outra sessão ou pista

A biblioteca guarda uma cópia só. O plug-in que carrega um item lê essa cópia,
então duas pistas, ou duas sessões, usam o mesmo arquivo sem duplicar. Quando
a sessão é salva, vale a regra normal do Sonora para arquivos de plug-in: a
sessão guarda a própria cópia em `Plugin Files`, e assim abre também em uma
máquina sem a sua biblioteca (veja [Arquivos de áudio ausentes](missing-files.md)
para saber como o Sonora trata arquivos que não encontra).

## Onde conseguir arquivos, e a licença

São sites e arquivos de outras pessoas. O Sonora não distribui, não embute e
não recomenda nenhum deles, e nenhum desses arquivos está no pacote nem no
repositório do Sonora.

- Capturas de amp: o TONE3000 hospeda capturas `.nam`. Escolha o download
  **A1** do perfil, não o A2.
- Respostas de caixa: pacotes gratuitos como o Origin Effects IR Cab Library
  e o faIR.

**Confira a licença de cada arquivo antes de usar em trabalho que você vai
publicar.** Cada autor define os próprios termos. Alguns permitem uso
comercial, outros não, e alguns não dizem nada. "Grátis para baixar" não é
licença. Registre o que você encontrou com `--licence` e `--licence-text`: a
lista mostra isso ao lado de cada item. Se não achar a licença, importe como
`unknown` e trate o arquivo como uso pessoal. Veja
[Licenças de modelos](model-licences.md).

## O que ela não faz

- Não baixa nada. Você traz os arquivos.
- Não converte uma captura de formato novo para o formato antigo.
- Não decide se você pode usar um arquivo. Ela registra o que você informa.
- Não treina nem copia uma captura a partir do plug-in ou do disco de outra
  pessoa.
