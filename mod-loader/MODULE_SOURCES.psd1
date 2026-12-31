# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.
# What the module "aao" takes of AAO's version of Flame (tools\Build-ModLoaderPackage.ps1). AAO's own sources (src) are
# compiled where they are: the standalone build and the module are made of the same files.
@{
    # Files of Flame that are no functions of the game: compiled into the module, or headers of declarations.
    FlameFiles = 'dk2\computer_player_flags.cpp', 'dk2\entities\entities_type.cpp', 'patches\logging.h', 'tools\flame_config.h'
    # The functions of the game AAO replaces stand between functions of Flame. Only they are taken, unchanged, each from
    # its first line to the first line that is a closing brace.
    Includes = @(
        'dk2/CBridge.h', 'dk2/CWorld.h', 'dk2/MyComputerPlayer.h', 'dk2/MyGameSession.h', 'dk2/MyMapInfo.h', 'dk2/PlayerDesc.h',
        'dk2/button/CButton.h', 'dk2/components/CFrontEndComponent.h', 'dk2/computer_player_flags.h', 'dk2/dk2_memory.h',
        'dk2/entities/CCreature.h', 'dk2/entities/CPlayer.h', 'dk2/entities/CRoom.h', 'dk2/entities/player/MyTask.h',
        'dk2/entities/player/MyTaskStack.h', 'dk2/utils/Pos2us.h', 'dk2_functions.h', 'dk2_globals.h',
        'aao_core.h', 'ai_diagnostics.h', 'lobby_keepers.h', 'observer_runtime.h'
    )
    Cut = @(
        @{ File = 'dk2\CBridge.cpp'; First = 'int dk2::CBridge::fun_441B00(int x, int y) {' }
        @{ File = 'dk2\MyComputerPlayer.cpp'; First = 'int dk2::MyComputerPlayer::tick() {' }
        @{ File = 'dk2\button\button_functions.cpp'
           First = 'uint8_t __cdecl dk2::Button_addAiPlayer(int a1, int a2, CFrontEndComponent *a3_frontend) {' }
        @{ File = 'dk2\button\button_functions.cpp'; First = 'char dk2::CFrontEndComponent::lobbyMapWasChanged(int a2) {' }
    )
    # Calls of AAO in its version of Flame that have no place in the module, with the reason. Every other call has to be
    # in module.cpp or in a function cut above: tests\test_mod_loader_module.py fails otherwise.
    NotInModule = @{
        'background'     = 'Background Execution changes decisions of Flame''s own loop and window; the module interface has only notifications there'
        'guards::'       = 'the guard at the map''s edge is part of the loader (map_edge_guard)'
        'noteHandDrop'   = 'development instrumentation of the standalone build (src\instrumentation.h); the module has none'
        'RunStart'       = 'development instrumentation of the standalone build, as runner below: how its program goes on after the set-up'
        'runner'         = 'development instrumentation of the standalone build (src\instrumentation.h): it would drive Flame''s own loop (further ticks, frames, the end of a match), and the module interface has only notifications there. The module has none'
        'toml_tables::'  = 'the format of flame\config.toml is Flame''s own'
        'window_size'    = 'the size of the window is an option of the loader (flame:window-size)'
    }
}