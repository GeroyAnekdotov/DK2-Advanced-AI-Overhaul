// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Observe selected Skirmish commands at the engine's queued-action dispatcher.
#include "ai_diagnostics.h"
#include "ai_vs_ai.h"
#include "diagnostic_scene_objects.h"
#include "diagnostic_room_names.h"

#include <cstdio>
#include <cstring>
#include <Windows.h>
#include <dk2/CWorld.h>
#include <dk2/GameAction.h>
#include <dk2/GameActionHandler.h>
#include <dk2/entities/CCreature.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/entities_type.h>
#include <dk2/room_type.h>
#include <dk2/world/map/MyMapElement.h>

namespace {
    constexpr uintptr_t handle138Rva = 0x1119C0;
    constexpr int fixedTile = 4096;

    unsigned low(uint32_t value) { return value & 0xFFFF; }
    unsigned high(uint32_t value) { return value >> 16; }

    const char *commandName(unsigned kind) {
        switch (kind) {
            case 0x28: return "tag_dig";
            case 0x29: return "untag_dig";
            case 0x2F: return "build_room_area";
            case 0x30: return "sell_room_tile";
            case 0x31: return "sell_room_area";
            case 0x36: return "cast_spell";
            case 0x39: return "pick_up_creature";
            case 0x3A: return "pick_up_creatures";
            case 0x3D: return "drop_from_hand";
            case 0x3E: return "slap_creature";
            case 0x6A: return "mark_creature";
            default: return nullptr;
        }
    }

    const dk2::CRoom *roomAt(const dk2::CWorld &world, int x, int y) {
        const auto &map = world.cmap;
        if (!map.opened || !map.mapElements || map.width <= 0 || map.width > 256 ||
            map.height <= 0 || map.height > 256 || x < 0 || y < 0 || x >= map.width || y >= map.height)
            return nullptr;
        return aao::sceneObject<dk2::CRoom>(map.mapElements[y * map.width + x]._roomIdFFF & 0xFFF);
    }

    struct CommandDetails {
        char area[320]{};
        char objects[448]{};
    };

    CommandDetails describeCommand(const dk2::CWorld &world, const dk2::CPlayer &player,
                                  const dk2::GameAction &action, unsigned kind) {
        CommandDetails details;
        auto &area = details.area;
        unsigned object = 0;
        unsigned target = 0;
        const dk2::CRoom *room = nullptr;
        switch (kind) {
            case 0x30:
                std::snprintf(area, sizeof(area), " x=%u y=%u", low(action.data1), high(action.data1));
                room = roomAt(world, low(action.data1), high(action.data1));
                break;
            case 0x28: case 0x29: case 0x31:
                std::snprintf(area, sizeof(area), " x=%d y=%d x2=%d y2=%d",
                    int(int16_t(low(action.data1))), int(int16_t(high(action.data1))),
                    int(int16_t(low(action.data2))), int(int16_t(high(action.data2))));
                if (kind == 0x31)
                    room = roomAt(world, int16_t(low(action.data1)), int16_t(high(action.data1)));
                break;
            case 0x2F:
                std::snprintf(area, sizeof(area), " room_type=%u room_name=%s x=%d y=%d x2=%d y2=%d",
                    action.data1 & 0xFF, aao::diagnosticRoomName(action.data1 & 0xFF),
                    int(int16_t(low(action.data2))), int(int16_t(high(action.data2))),
                    int(int16_t(low(action.data3))), int(int16_t(high(action.data3))));
                break;
            case 0x36:
                std::snprintf(area, sizeof(area),
                    " spell_id=%u spell_arg_raw=%u x_fixed=%d y_fixed=%d",
                    action.data1 & 0xFF, high(action.data1), int32_t(action.data2), int32_t(action.data3));
                break;
            case 0x3D: {
                const int x = int32_t(action.data1), y = int32_t(action.data2);
                target = low(action.data3);
                const auto count = player.thingsInHand_count;
                if (count && count <= std::size(player.thingsInHand)) object = player.thingsInHand[count - 1];
                if (!target && x >= 0 && y >= 0) room = roomAt(world, x / fixedTile, y / fixedTile);
                std::snprintf(area, sizeof(area), " x_fixed=%d y_fixed=%d target_id=%u", x, y, target);
                break;
            }
            case 0x39: case 0x3E: case 0x6A:
                object = low(action.data1);
                break;
        }
        if (room) {
            const auto used = std::strlen(area);
            std::snprintf(area + used, sizeof(area) - used, " target_room_id=%u target_room_type=%u target_room_name=%s",
                unsigned(room->f0_tagId), unsigned(room->typeId), aao::diagnosticRoomName(room->typeId));
        }
        if (object) {
            std::snprintf(details.objects, sizeof(details.objects), " object_id=%u", object);
            if (const auto *creature = aao::sceneObject<dk2::CCreature>(object)) {
                const auto used = std::strlen(details.objects);
                std::snprintf(details.objects + used, sizeof(details.objects) - used,
                    " creature_type=%u creature_name=%s level=%u object_owner=%u",
                    unsigned(creature->typeId), CCreature_typeId_toString(creature->typeId),
                    unsigned(creature->level), unsigned(creature->f24_playerId));
            }
        }
        if (kind == 0x3A) {
            constexpr const char *prefix = " objects=";
            auto used = std::snprintf(details.objects, sizeof(details.objects), "%s", prefix);
            bool first = true;
            for (unsigned id : { low(action.data1), high(action.data1), low(action.data2),
                                 high(action.data2), low(action.data3), high(action.data3) }) {
                if (!id) continue;
                const auto *creature = aao::sceneObject<dk2::CCreature>(id);
                used += std::snprintf(details.objects + used, sizeof(details.objects) - used,
                    "%s%u:%d:%d:%d", first ? "" : ",", id,
                    creature ? int(creature->typeId) : -1, creature ? int(creature->level) : -1,
                    creature ? int(creature->f24_playerId) : -1);
                first = false;
            }
            if (first) std::snprintf(details.objects + used, sizeof(details.objects) - used, "-");
        }
        return details;
    }
}

int dk2::GameActionHandler::handle138(CWorld *world, uint32_t kind, GameAction *action) {
    // Flame replaces the reference in CWorld::tick. The original function body stays intact.
    using Dispatch = int (__thiscall *)(GameActionHandler *, CWorld *, uint32_t, GameAction *);
    static const auto dispatch = reinterpret_cast<Dispatch>(
        reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + handle138Rva);
    // In an AI vs AI match a computer player controls the local slot and the human only observes. A queued keeper
    // command of that slot is not dispatched; 0 is the native result for an action the dispatcher does not handle.
    // The stock AI's own actions use the direct action table (0050E5C0) and never pass here.
    if (world && action && aao::aiVsAiRefusesLocalCommand(*world, action->playerTagId, kind)) return 0;
    const char *name = commandName(kind);
    if (!name || !world || !action || !aao::humanCommandsEnabled(*world))
        return dispatch(this, world, kind, action);

    const unsigned owner = action->playerTagId;
    const auto *player = aao::sceneObject<CPlayer>(owner);
    if (!player || player->plist != &world->playerList || player->computerPlayerOn ||
        player->f0_tagId != world->v_getMEPlayerTagId())
        return dispatch(this, world, kind, action);

    const unsigned tick = world->getGameTick();
    const auto before = *action;
    const auto details = describeCommand(*world, *player, before, kind);
    const unsigned handCount = player->thingsInHand_count;
    const int result = dispatch(this, world, kind, action);
    const auto *after = aao::sceneObject<CPlayer>(owner);
    char fields[1100];
    std::snprintf(fields, sizeof(fields),
        "source=human_command command=%s opcode=%u handler_result=%d hand_before=%u hand_after=%d "
        "data1=%u data2=%u data3=%u%s%s", name, kind, result, handCount,
        after ? int(after->thingsInHand_count) : -1, before.data1, before.data2, before.data3,
        details.area, details.objects);
    aao::emitHumanCommand(owner, tick, fields);
    return result;
}
