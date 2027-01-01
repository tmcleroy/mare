// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// player_backup.h where a program of MARE's starts: how far it is, in a small window when it takes long; its words in the
// launcher's languages; and, for a game started by itself, the whole of it (the launcher's is launcher/src/backups.cpp).
#pragma once

#ifndef MARE_BACKUP_I18N // (naomi/port, which has a copy of its own, has included that)
#include "../recomp-common/i18n.h"
#endif
#include "player_backup.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <string>

namespace mare::backup {

inline constexpr recomp::i18n::Entry kSpanishWords[] = {
    {"MARE: copying your settings and saves…", "MARE: copiando tus ajustes y partidas…"},
    {"SETTINGS AND SAVES NOT BACKED UP: SEE THE LAUNCHER", "AJUSTES Y PARTIDAS SIN COPIA: MIRA EL LANZADOR"},
    {"there is not enough room on the disk ({} needed)", "no hay espacio suficiente en el disco (se necesitan {})"},
    {"MARE can't write to {}", "MARE no puede escribir en {}"},
    {"{} can't be read", "no se puede leer {}"},
    {"another MARE program is still making one", "otro programa de MARE todavía está haciendo una"},
    {"{} in the backup is damaged", "{} está dañado en la copia"},
    {"the backup is no longer there", "la copia ya no está ahí"},
    {"Choose…", "Elegir…"},
    {"Close", "Cerrar"},
    {"a game is running", "hay un juego abierto"},
    {"Wait until the update is done.", "Espera a que termine la actualización."},
    {"The restore could not be started: MARE can't write to {}. Nothing was changed.", "No se pudo iniciar la restauración: MARE no puede escribir en {}. No se cambió nada."},
    {"The launcher could not be started again. Nothing was changed.", "No se pudo reiniciar el lanzador. No se cambió nada."},
    {"Restore", "Restaurar"},
    {"Press again", "Pulsa otra vez"},
    {"Quit the game that is running first.", "Cierra antes el juego que está abierto."},
    {"Your settings and saves could not be backed up", "No se pudo hacer una copia de tus ajustes y partidas"},
    {"The reason: {}. You can play as always; it is tried again at the next start.", "El motivo: {}. Puedes jugar como siempre; se intentará de nuevo la próxima vez que abras el lanzador."},
    {"Your earlier settings of {} are still in their old folder, and will be brought in once a backup can be made.", "Tus ajustes anteriores de {} siguen en su carpeta antigua y se traerán cuando se pueda hacer una copia."},
    {"Not everything could be backed up", "No se pudo copiar todo"},
    {"The rest was backed up, but {}.", "El resto se copió, pero {}."},
    {"Your settings and saves were put back", "Tus ajustes y partidas se han restaurado"},
    {"Your settings and saves could not all be put back", "No se pudieron restaurar todos tus ajustes y partidas"},
    {"The reason: {}. Nothing was changed.", "El motivo: {}. No se cambió nada."},
    {"your settings and saves could not be backed up first: {}.", "no se pudo hacer antes una copia de tus ajustes y partidas: {}."},
};
inline constexpr recomp::i18n::Entry kPortugueseWords[] = {
    {"MARE: copying your settings and saves…", "MARE: copiando suas configurações e jogos salvos…"},
    {"SETTINGS AND SAVES NOT BACKED UP: SEE THE LAUNCHER", "CONFIGURAÇÕES E SAVES SEM CÓPIA: VEJA O LAUNCHER"},
    {"there is not enough room on the disk ({} needed)", "não há espaço suficiente no disco (são necessários {})"},
    {"MARE can't write to {}", "o MARE não consegue gravar em {}"},
    {"{} can't be read", "não é possível ler {}"},
    {"another MARE program is still making one", "outro programa do MARE ainda está fazendo uma"},
    {"{} in the backup is damaged", "{} está danificado na cópia"},
    {"the backup is no longer there", "a cópia não está mais lá"},
    {"Choose…", "Escolher…"},
    {"Close", "Fechar"},
    {"a game is running", "há um jogo aberto"},
    {"Wait until the update is done.", "Espere a atualização terminar."},
    {"The restore could not be started: MARE can't write to {}. Nothing was changed.", "Não foi possível iniciar a restauração: o MARE não consegue gravar em {}. Nada foi alterado."},
    {"The launcher could not be started again. Nothing was changed.", "Não foi possível reiniciar o launcher. Nada foi alterado."},
    {"Restore", "Restaurar"},
    {"Press again", "Aperte de novo"},
    {"Quit the game that is running first.", "Feche antes o jogo que está aberto."},
    {"Your settings and saves could not be backed up", "Não foi possível copiar suas configurações e saves"},
    {"The reason: {}. You can play as always; it is tried again at the next start.", "O motivo: {}. Você pode jogar normalmente; uma nova tentativa será feita na próxima vez que o launcher abrir."},
    {"Your earlier settings of {} are still in their old folder, and will be brought in once a backup can be made.", "Suas configurações anteriores de {} continuam na pasta antiga e serão trazidas quando for possível fazer uma cópia."},
    {"Not everything could be backed up", "Não foi possível copiar tudo"},
    {"The rest was backed up, but {}.", "O restante foi copiado, mas {}."},
    {"Your settings and saves were put back", "Suas configurações e saves foram restaurados"},
    {"Your settings and saves could not all be put back", "Não foi possível restaurar todas as suas configurações e saves"},
    {"The reason: {}. Nothing was changed.", "O motivo: {}. Nada foi alterado."},
    {"your settings and saves could not be backed up first: {}.", "não foi possível copiar antes suas configurações e saves: {}."},
};
inline constexpr recomp::i18n::Entry kKoreanWords[] = {
    {"MARE: copying your settings and saves…", "MARE: 설정과 저장 데이터를 복사하는 중…"},
    {"SETTINGS AND SAVES NOT BACKED UP: SEE THE LAUNCHER", "설정과 저장 데이터가 백업되지 않음: 런처를 확인하세요"},
    {"there is not enough room on the disk ({} needed)", "디스크 공간이 부족합니다({} 필요)"},
    {"MARE can't write to {}", "MARE가 {}에 쓸 수 없습니다"},
    {"{} can't be read", "{}을(를) 읽을 수 없습니다"},
    {"another MARE program is still making one", "다른 MARE 프로그램이 아직 백업을 만들고 있습니다"},
    {"{} in the backup is damaged", "백업의 {}이(가) 손상되었습니다"},
    {"the backup is no longer there", "백업이 더 이상 없습니다"},
    {"Choose…", "선택…"},
    {"Close", "닫기"},
    {"a game is running", "게임이 실행 중입니다"},
    {"Wait until the update is done.", "업데이트가 끝날 때까지 기다리세요."},
    {"The restore could not be started: MARE can't write to {}. Nothing was changed.", "복원을 시작하지 못했습니다. MARE가 {}에 쓸 수 없습니다. 바뀐 것은 없습니다."},
    {"The launcher could not be started again. Nothing was changed.", "런처를 다시 시작하지 못했습니다. 바뀐 것은 없습니다."},
    {"Restore", "복원"},
    {"Press again", "한 번 더 누르세요"},
    {"Quit the game that is running first.", "실행 중인 게임을 먼저 종료하세요."},
    {"Your settings and saves could not be backed up", "설정과 저장 데이터를 백업하지 못했습니다"},
    {"The reason: {}. You can play as always; it is tried again at the next start.", "이유: {}. 평소처럼 플레이할 수 있으며, 다음에 시작할 때 다시 시도합니다."},
    {"Your earlier settings of {} are still in their old folder, and will be brought in once a backup can be made.", "{}의 이전 설정은 예전 폴더에 그대로 있으며, 백업할 수 있게 되면 가져옵니다."},
    {"Not everything could be backed up", "일부를 백업하지 못했습니다"},
    {"The rest was backed up, but {}.", "나머지는 백업했지만 {}."},
    {"Your settings and saves were put back", "설정과 저장 데이터를 복원했습니다"},
    {"Your settings and saves could not all be put back", "설정과 저장 데이터를 모두 복원하지 못했습니다"},
    {"The reason: {}. Nothing was changed.", "이유: {}. 바뀐 것은 없습니다."},
    {"your settings and saves could not be backed up first: {}.", "먼저 설정과 저장 데이터를 백업하지 못했습니다: {}."},
};
inline void AddWords() {
    static const bool once = [] {
        recomp::i18n::Add("es", kSpanishWords);
        recomp::i18n::Add("pt-BR", kPortugueseWords);
        recomp::i18n::Add("ko", kKoreanWords);
        return true;
    }();
    (void)once;
}

// The window's title, in the language chosen in the launcher (read from launcher.ini, nothing else has been yet), else the system's
inline std::string Title(const fs::path &home) {
    AddWords();
    std::string chosen, section;
    std::ifstream in(Long(home) / "launcher.ini");
    for (std::string line; std::getline(in, line);) {
        line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char c) { return c == ' ' || c == '\r' || c == '\t'; }), line.end());
        if (!line.empty() && line[0] == '[') {
            section = line;
        } else if (section == "[launcher]" && line.rfind("language=", 0) == 0) {
            chosen = line.substr(9);
        }
    }
    std::vector<std::string> preferred = recomp::i18n::FromEnvironment();
    int count = 0;
    if (SDL_Locale **locales = SDL_GetPreferredLocales(&count)) {
        for (int i = 0; i < count; i++) {
            preferred.push_back(std::string(locales[i]->language ? locales[i]->language : "") + (locales[i]->country ? std::string("-") + locales[i]->country : ""));
        }
        SDL_free(locales);
    }
    const std::string before = recomp::i18n::Current();
    recomp::i18n::SetLanguage(recomp::i18n::Resolve(chosen, preferred));
    const std::string title = recomp::Tr("MARE: copying your settings and saves…");
    recomp::i18n::SetLanguage(before);
    return title;
}

// How far a backup or a restore is, in a small window once it has taken 0.7 s (its title says what; a bar fills)
class Window {
public:
    Window(const fs::path &home, bool shown) : m_home(home), m_shown(shown && !std::getenv("MARE_HIDDEN_WINDOW")), m_from(SDL_GetTicks()) {}
    ~Window() {
        SDL_DestroyRenderer(m_renderer);
        SDL_DestroyWindow(m_window);
        if (m_video) {
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
        }
    }
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;
    void operator()(uint64_t done, uint64_t all) {
        const Uint64 now = SDL_GetTicks();
        if (!m_shown || now - m_from < 700 || now - m_drawn < 33) {
            return;
        }
        m_drawn = now;
        if (!m_video) {
            m_video = SDL_InitSubSystem(SDL_INIT_VIDEO);
            if (!m_video || !SDL_CreateWindowAndRenderer(Title(m_home).c_str(), 520, 72, 0, &m_window, &m_renderer)) {
                m_shown = false;
                return;
            }
        }
        for (SDL_Event event; SDL_PollEvent(&event);) {
        }
        SDL_SetRenderDrawColor(m_renderer, 20, 20, 28, 255);
        SDL_RenderClear(m_renderer);
        const SDL_FRect bar{24, 28, 472, 16}, part{24, 28, 472.0f * static_cast<float>(all ? static_cast<double>(done) / static_cast<double>(all) : 0), 16};
        SDL_SetRenderDrawColor(m_renderer, 60, 60, 74, 255);
        SDL_RenderFillRect(m_renderer, &bar);
        SDL_SetRenderDrawColor(m_renderer, 0, 255, 0, 255);
        SDL_RenderFillRect(m_renderer, &part);
        SDL_RenderPresent(m_renderer);
    }

private:
    fs::path m_home;
    bool m_shown, m_video = false;
    Uint64 m_from, m_drawn = 0;
    SDL_Window *m_window = nullptr;
    SDL_Renderer *m_renderer = nullptr;
};

inline std::string Said(const std::string &problem, const std::string &about) {
    AddWords();
    return recomp::i18n::TrFormat(problem.c_str(), {about});
}

// The CRT's own settings, which the shared arcade screen keeps for every port (recomp-common/arcade_screen.cpp)
inline fs::path CrtFile() {
    char *folder = SDL_GetPrefPath("recomp", "CRT");
    const fs::path file = folder ? Path(folder) / "crt.ini" : fs::path();
    SDL_free(folder);
    return file;
}

// A game's start, its arguments known and nothing of the player's read: true when a backup was needed and could not be made.
// (Started by the launcher, that has made it, and this reads one small file)
inline bool GameStart(const std::string &settings, const char *program_folder, bool shown) {
    if (settings.empty() || !program_folder) {
        return false;
    }
    Where where;
    where.home = HomeOf(Path(settings));
    if (where.home.empty()) {
        return false;
    }
    if (!std::getenv("MARE_HOME")) {
        where.shared["CRT"] = CrtFile();
    }
    Stamp(where, Path(program_folder));
    static Playing playing; // (until the program ends)
    Window window(where.home, shown);
    const Result result = BeforeStart(where, [&](uint64_t done, uint64_t all) { window(done, all); });
    if (result.Failed()) {
        std::fprintf(stderr, "backup: none could be made: %s\n", recomp::i18n::Format(result.problem, {result.about}).c_str());
    } else if (result.state == Result::State::Made) {
        std::printf("backup: %s (%zu files, %s)\n", result.name.c_str(), result.files, Size(result.bytes).c_str());
    }
    playing.Hold(where.home);
    return result.Failed();
}

} // namespace mare::backup
