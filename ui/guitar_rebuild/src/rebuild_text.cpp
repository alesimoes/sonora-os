// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_rebuild/rebuild_text.h"

#include <cmath>
#include <cstdio>

namespace sonora::ui_guitar_rebuild {

namespace {

struct Pair {
    const char* en;
    const char* pt;
};

// Indexed by Key; the order is the enum's (checked by the test).
const Pair kTable[] = {
    {"Guitar Rebuild", "Guitar Rebuild"},
    {"REFERENCE", "REFER\xC3\x8ANCIA"},
    {"Choose file...", "Escolher arquivo..."},
    {"Suggest {length} s", "Sugerir {length} s"},
    {"Use region", "Usar regi\xC3\xA3o"},
    {"GUITAR BUS", "BARRAMENTO DE GUITARRA"},
    {"Choose a bus", "Escolha um barramento"},
    {"Analyse", "Analisar"},
    {"Analyse again", "Analisar de novo"},
    {"BAND CURVE", "CURVA DE BANDAS"},
    {"Yours now", "Agora"},
    {"Target (reference)", "Alvo (refer\xC3\xAAncia)"},
    {"After chain", "Depois da cadeia"},
    {"After chain: after Analyse", "Depois da cadeia: ap\xC3\xB3s Analisar"},
    {"METERS", "MEDIDORES"},
    {"Mud", "Lama"},
    {"Harsh", "Aspereza"},
    {"WITHIN", "DENTRO"},
    {"BEYOND", "FORA"},
    {"-", "-"},
    {"EQ (corrective, {n} bands)", "EQ (corretivo, {n} bandas)"},
    {"No corrective EQ: the guitar bus is already within tolerance.",
     "Sem EQ corretivo: o barramento j\xC3\xA1 est\xC3\xA1 dentro da toler\xC3\xA2ncia."},
    {"LAYERS (sends from the guitar bus)", "CAMADAS (envios do barramento de guitarra)"},
    {"No layers needed.", "Nenhuma camada necess\xC3\xA1ria."},
    {"over limit", "acima do limite"},
    {"NOTES", "NOTAS"},
    {"Apply as one undo step", "Aplicar em um passo de desfazer"},
    {"Undo", "Desfazer"},
    {"Cancel", "Cancelar"},
    {"Close", "Fechar"},
    {"Help: what Guitar Rebuild does", "Ajuda: o que o Guitar Rebuild faz"},
    {"Guitar Rebuild measures your guitar bus and a reference region, then proposes a corrective EQ and up to "
     "four parallel layers. Every value is shown before you apply it. Apply adds them as ordinary inserts and "
     "sends in one undo step. The reference is a mix, not a clean guitar: its target is an approximate guide, "
     "so the window says so and shows what it cannot reach. Nothing is hidden: any inserts it adds can be "
     "edited or removed by hand.",
     "O Guitar Rebuild mede o barramento de guitarra e uma regi\xC3\xA3o de refer\xC3\xAAncia, depois prop\xC3\xB5"
     "e um EQ corretivo e at\xC3\xA9 quatro camadas paralelas. Todo valor aparece antes de voc\xC3\xAA aplicar. "
     "Aplicar cria inserts e envios comuns em um \xC3\xBAnico passo de desfazer. A refer\xC3\xAAncia \xC3\xA9 "
     "uma mixagem, n\xC3\xA3o uma guitarra limpa: o alvo \xC3\xA9 um guia aproximado, e a janela diz isso e "
     "mostra o que n\xC3\xA3o alcan\xC3\xA7"
     "a. Nada fica escondido: qualquer insert criado pode ser editado ou removido \xC3\xA0 m\xC3\xA3o."},
    {"Low", "Graves"},
    {"Body", "Corpo"},
    {"Low-mid", "M\xC3\xA9""dio-grave"},
    {"Presence", "Presen\xC3\xA7""a"},
    {"Bite", "Ataque"},
    {"Fizz", "Chiado"},
    {"ceiling", "teto"},
    {"Bell", "Sino"},
    {"Low shelf", "Shelf grave"},
    {"High shelf", "Shelf agudo"},
    {"High pass", "Passa-altas"},
    {"Low pass", "Passa-baixas"},
    {"Band {low} to {high} Hz", "Banda {low} a {high} Hz"},
    {"Notch {hz} Hz  {db} dB  Q {q}", "Notch {hz} Hz  {db} dB  Q {q}"},
    {"No notch", "Sem notch"},
    {"Drive {db} dB", "Drive {db} dB"},
    {"Send {db} dB", "Envio {db} dB"},
    {"Width {pct} %", "Largura {pct} %"},
    {"(no Imager)", "(sem Imager)"},
    {"now", "agora"},
    {"target", "alvo"},
    {"after", "depois"},
    {"Loudness {lu} LU (limit 0.5)   Low mono correlation {corr} (min 0.80)",
     "Loudness {lu} LU (limite 0,5)   Correla\xC3\xA7\xC3\xA3o mono graves {corr} (m\xC3\xADn. 0,80)"},
    {"Low mono correlation", "Correla\xC3\xA7\xC3\xA3o mono graves"},
    {"The reference is a mix, so the target is approximate.",
     "A refer\xC3\xAAncia \xC3\xA9 uma mixagem, ent\xC3\xA3o o alvo \xC3\xA9 aproximado."},
    {"Drop a reference audio file here, or choose a file.",
     "Solte aqui um arquivo de \xC3\xA1udio de refer\xC3\xAAncia, ou escolha um arquivo."},
    {"Mark 5 to 30 s where the guitar is exposed.", "Marque 5 a 30 s onde a guitarra aparece sozinha."},
    {"Choose the guitar bus to analyse.", "Escolha o barramento de guitarra a analisar."},
    {"Ready. Analysis runs offline; no network.", "Pronto. A an\xC3\xA1lise roda offline; sem rede."},
    {"Analysing: step {n} of 4, {step}.", "Analisando: passo {n} de 4, {step}."},
    {"Matched: every region within tolerance. The reference is approximate.",
     "Equilibrado: todas as regi\xC3\xB5""es dentro da toler\xC3\xA2ncia. A refer\xC3\xAAncia \xC3\xA9 aproximada."},
    {"Outside tolerance: {why}. {n} rows beyond. Apply is still available; the notes say what the chain cannot reach.",
     "Fora da toler\xC3\xA2ncia: {why}. {n} linhas fora. Aplicar continua dispon\xC3\xADvel; as notas dizem o que a "
     "cadeia n\xC3\xA3o alcan\xC3\xA7"
     "a."},
    {"No change needed: the guitar bus is within tolerance of the reference.",
     "Nenhuma mudan\xC3\xA7""a necess\xC3\xA1ria: o barramento de guitarra est\xC3\xA1 dentro da toler\xC3\xA2ncia "
     "da refer\xC3\xAAncia."},
    {"Stop the recording first. Guitar Rebuild does not change the session while a take records.",
     "Pare a grava\xC3\xA7\xC3\xA3o primeiro. O Guitar Rebuild n\xC3\xA3o altera a sess\xC3\xA3o enquanto um take "
     "grava."},
    {"The session changed after the analysis. Nothing was applied. Analyse again.",
     "A sess\xC3\xA3o mudou depois da an\xC3\xA1lise. Nada foi aplicado. Analise de novo."},
    {"Applied as one undo step. Undo restores the guitar bus and its sends.",
     "Aplicado em um passo de desfazer. Desfazer restaura o barramento de guitarra e seus envios."},
    {"Undo is no longer this step. Undo the later edits first, one step at a time.",
     "Desfazer j\xC3\xA1 n\xC3\xA3o \xC3\xA9 este passo. Desfa\xC3\xA7"
     "a as edi\xC3\xA7\xC3\xB5""es posteriores primeiro, um passo de cada vez."},
    {"This file cannot be read as audio.", "Este arquivo n\xC3\xA3o pode ser lido como \xC3\xA1udio."},
    {"The file is shorter than 5 s.", "O arquivo tem menos de 5 s."},
    {"The region has no signal. Mark another region.", "A regi\xC3\xA3o n\xC3\xA3o tem sinal. Marque outra regi\xC3\xA3o."},
    {"Analysis failed: {message}", "An\xC3\xA1lise falhou: {message}"},
    {"Analysis interrupted: the analyser stopped before it wrote a result. Nothing was kept.",
     "An\xC3\xA1lise interrompida: o analisador parou antes de gravar um resultado. Nada foi mantido."},
    {"The analysis result was not valid: {message}",
     "O resultado da an\xC3\xA1lise n\xC3\xA3o era v\xC3\xA1lido: {message}"},
    {"The analyser is not available in this build, so Analyse is off.",
     "O analisador n\xC3\xA3o est\xC3\xA1 dispon\xC3\xADvel nesta vers\xC3\xA3o; Analisar est\xC3\xA1 desligado."},
    {"Nothing was applied: {message}", "Nada foi aplicado: {message}"},
    {"Region {length} s ({start} to {end} s)", "Regi\xC3\xA3o {length} s ({start} a {end} s)"},
    {"reading the reference", "lendo a refer\xC3\xAAncia"},
    {"measuring the guitar bus", "medindo o barramento de guitarra"},
    {"solving the layers", "resolvendo as camadas"},
    {"rendering the prediction", "renderizando a previs\xC3\xA3o"},
    {"Analysing: iteration {n}, residual {db} dB.", "Analisando: itera\xC3\xA7\xC3\xA3o {n}, res\xC3\xADduo {db} dB."},
    {"Stop", "Parar"},
    {"Tolerance", "Toler\xC3\xA2ncia"},
    {"within tolerance", "dentro da toler\xC3\xA2ncia"},
    {"precision exhausted", "precis\xC3\xA3o esgotada"},
    {"band cap reached", "limite de bandas atingido"},
    {"{n} iterations, stopped: {why}", "{n} itera\xC3\xA7\xC3\xB5""es, parou: {why}"},
    {"Within tolerance", "Dentro da toler\xC3\xA2ncia"},
    {"Outside tolerance: {why}. Apply is still available.",
     "Fora da toler\xC3\xA2ncia: {why}. Aplicar continua dispon\xC3\xADvel."},
    {"EQ preview ({n} bands, not added: the render already holds them)",
     "Pr\xC3\xA9-visualiza\xC3\xA7\xC3\xA3o do EQ ({n} bandas, n\xC3\xA3o adicionadas: a renderiza\xC3\xA7\xC3\xA3o j\xC3\xA1 as cont\xC3\xA9m)"},
    {"Apply adds the rendered guitar as a new track. The guitar bus is not muted: mute it, or the guitar plays twice.",
     "Aplicar adiciona a guitarra renderizada como uma nova faixa. O barramento de guitarra n\xC3\xA3o \xC3\xA9 silenciado: silencie-o, ou a guitarra toca duas vezes."},
    {"Remaining difference", "Diferen\xC3\xA7""a restante"},
};

}  // namespace

const char* text(Lang lang, Key key) {
    const Pair& p = kTable[static_cast<std::size_t>(key)];
    return lang == Lang::Pt ? p.pt : p.en;
}

std::size_t text_count() { return sizeof kTable / sizeof kTable[0]; }

std::string subst(std::string pattern, const std::string& name, const std::string& value) {
    const std::string token = "{" + name + "}";
    for (std::size_t at = pattern.find(token); at != std::string::npos; at = pattern.find(token, at + value.size()))
        pattern.replace(at, token.size(), value);
    return pattern;
}

std::string number(double v, int decimals, Lang lang, bool signed_value) {
    char buf[48];
    if (std::fabs(v) < 0.5 * std::pow(10.0, -decimals)) v = 0.0;  // no "-0.0"
    std::snprintf(buf, sizeof buf, signed_value ? "%+.*f" : "%.*f", decimals, v);
    std::string s = buf;
    if (lang == Lang::Pt)
        for (char& c : s)
            if (c == '.') c = ',';
    return s;
}

}  // namespace sonora::ui_guitar_rebuild
