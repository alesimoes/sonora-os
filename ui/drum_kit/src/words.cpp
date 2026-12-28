// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_drum_kit/words.h"

#include <cmath>

namespace sonora::ui_drum_kit {

const Words& words(bool portuguese) {
    static const Words en{
        "Drum Kit Maker", "Close", "Hits from files", "From a song", "Kits",
        "Kick", "Snare", "+ Kick", "+ Snare", "Remove", "Play", "Stop",
        "Kit name", "Save", "Save and load", "Replace", "Load", "Delete", "Delete it?",
        "Find a hit file and add it as the kick or the snare. Several hits of one drum take turns.",
        "No hit added yet.", "No kit saved yet.", "Up",
        "Choose file", "Choose a song, a drum track or a solo drum passage. Solo drums give the best kit.",
        "From (s)", "To (s)", "Whole song", "Analyze", "Analyzing. Separating a song takes minutes.",
        "Song", "Drums only", "Kick only", "Snare only",
        "Without an installed separator model, hits from a song have other instruments in them "
        "and the snare will probably not be usable.",
        "Accept", "Reject", "Back to suggested", "In song", "Use this hit",
        "One hit", "Composite", "All kept", "Leave out", "Undo",
        "Good", "Usable", "Poor",
        "Kept on this computer and in sessions that use it. Releasing music with hits from someone "
        "else's recording may need their permission.",
        "Give the kit a name.", "Add a kick or a snare hit first.", "Saved.", "Kit loaded.",
        "Open this from AS Drum Trigger to load a kit.", "Not while a take is recording.",
        "This engine cannot play a preview.",
        "There are unsaved choices. Close again to discard them.", "The file is not there.",
        "Wait for the analysis to end, or stop it.", "This engine cannot load files into a plugin.",
        "Kit loaded; set Timing to Aligned on the plugin.", "Kit deleted."};
    static const Words pt{
        "Criador de kit de bateria", "Fechar", "Golpes de arquivos", "De uma música", "Kits",
        "Bumbo", "Caixa", "+ Bumbo", "+ Caixa", "Remover", "Tocar", "Parar",
        "Nome do kit", "Salvar", "Salvar e carregar", "Substituir", "Carregar", "Apagar", "Apagar mesmo?",
        "Ache o arquivo de um golpe e adicione como bumbo ou caixa. Vários golpes da mesma peça se alternam.",
        "Nenhum golpe adicionado.", "Nenhum kit salvo.", "Acima",
        "Escolher arquivo",
        "Escolha uma música, uma faixa de bateria ou um trecho só de bateria. Bateria solo dá o melhor kit.",
        "De (s)", "Até (s)", "Música inteira", "Analisar", "Analisando. Separar uma música leva minutos.",
        "Música", "Só bateria", "Só bumbo", "Só caixa",
        "Sem um modelo separador instalado, os golpes tirados de uma música vêm com outros instrumentos "
        "e a caixa provavelmente não servirá.",
        "Aceitar", "Rejeitar", "Voltar ao sugerido", "Na música", "Usar este golpe",
        "Um golpe", "Composto", "Todos aceitos", "Deixar fora", "Desfazer",
        "Bom", "Utilizável", "Fraco",
        "Fica neste computador e nas sessões que o usam. Lançar música com golpes da gravação de outra "
        "pessoa pode exigir a permissão dela.",
        "Dê um nome ao kit.", "Adicione um golpe de bumbo ou de caixa primeiro.", "Salvo.", "Kit carregado.",
        "Abra pelo AS Drum Trigger para carregar um kit.", "Não durante uma gravação.",
        "Este motor não toca prévia.",
        "Há escolhas não salvas. Feche de novo para descartar.", "O arquivo não está lá.",
        "Espere a análise terminar, ou pare.", "Este motor não carrega arquivos em plugin.",
        "Kit carregado; ponha Timing em Aligned no plugin.", "Kit apagado."};
    return portuguese ? pt : en;
}

std::string verdict_text(const Words& w, drumkit::Verdict v) {
    switch (v) {
    case drumkit::Verdict::Good: return w.good;
    case drumkit::Verdict::Usable: return w.usable;
    case drumkit::Verdict::Poor: break;
    }
    return w.poor;
}

std::string reason_text(bool pt, const drumkit::Reason& r) {
    using drumkit::ReasonCode;
    const std::string n = std::to_string(std::lround(r.value));
    switch (r.code) {
    case ReasonCode::NextHit: return (pt ? "próximo golpe após " : "next hit after ") + n + " ms";
    case ReasonCode::OtherInstruments: return pt ? "outros instrumentos por baixo" : "other instruments under it";
    case ReasonCode::CymbalTail: return pt ? "cauda de prato" : "cymbal tail";
    case ReasonCode::NotQuietBefore: return pt ? "som logo antes do golpe" : "sound just before the hit";
    case ReasonCode::Clipped: return pt ? "clipado" : "clipped";
    case ReasonCode::UnlikeItsClass: return pt ? "diferente dos outros" : "unlike the others";
    case ReasonCode::NoSeparator: break;
    }
    return pt ? "cortado da música inteira" : "cut from the full mix";
}

}  // namespace sonora::ui_drum_kit
