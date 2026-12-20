// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Read-only native room capacity for diagnostics (development samples and player activity); no decision reads these
// values.

#include "aao_core.h"
#include "diagnostic_scene_objects.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <dk2/CWorld.h>
#include <dk2/entities/CObject.h>
#include <dk2/entities/CRoom.h>
#include <dk2/entities/CThing.h>
#include <dk2/entities/data/MyObjectDataObj.h>
#include <dk2/entities/data/MyRoomDataObj.h>
#include <dk2/world/map/MyMapElement.h>
#include <dk2/world/nav/MyNavigationSystem.h>
#include <dk2_globals.h>

using namespace aao;

namespace {
    // The engine stores "no capacity" as 0xFFFF.
    unsigned boundedNativeCapacity(unsigned raw) { return raw == UINT16_MAX ? 0u : raw; }

    template <class Observe>
    void visitRoomSlabs(const dk2::CWorld &world, const dk2::CRoom &room, Observe observe) {
        const auto &map = world.cmap;
        if (!map.opened || !map.mapElements || map.width <= 0 || map.height <= 0) return;
        auto point = room.firstSlab;
        for (unsigned count = 0; count < room.size && (point.x || point.y); ++count) {
            if (point.x >= map.width || point.y >= map.height) break;
            auto &tile = map.mapElements[point.y * map.width + point.x];
            if ((tile._roomIdFFF & 0xFFF) != room.f0_tagId) break;
            observe(tile);
            point = tile.nextSlab;
        }
    }

    template <class Observe>
    void visitSlabObjects(const dk2::MyMapElement &tile, Observe observe) {
        SceneTags seen;
        // Native slab visitors follow the CThing mapWho link for every entry on the slab.
        for (unsigned tag = tile.sceneObjIdx; tag;) {
            if (tag >= sceneSize || seen.test(tag) || !dk2::sceneObjectsPresent[tag]) break;
            const auto *entry = dk2::sceneObjects[tag];
            if (!entry || entry->f0_tagId != tag) break;
            seen.set(tag);
            if (const auto *object = sceneObject<dk2::CObject>(tag)) observe(*object);
            tag = static_cast<const dk2::CThing *>(entry)->f8_mapWhoNodeY;
        }
    }

    std::span<const unsigned char, 6> workshopFurnitureTypes(const dk2::MyRoomDataObj &data) {
        return std::span<const unsigned char, 6>(
            reinterpret_cast<const unsigned char *>(&data) + offsetof(dk2::MyRoomDataObj, f431), 6);
    }

    unsigned listedRoomFurniture(const dk2::CRoom &room, unsigned count = 6) {
        if (!room.pRoomDataObj) return 0;
        const auto types = workshopFurnitureTypes(*room.pRoomDataObj).first(count);
        unsigned furniture = 0;
        SceneTags visited;
        for (auto tag = room.autoPlacedObjectList; tag;) {
            const auto *object = sceneObject<dk2::CObject>(tag, visited);
            if (!object) return 0;
            furniture += object->typeId && std::find(types.begin(), types.end(), object->typeId) != types.end();
            tag = object->autoPlacedObjectNode.y;
        }
        return furniture;
    }

    unsigned roomInteriorTiles(const dk2::CWorld &world, const dk2::CRoom &room) {
        unsigned interiors = 0;
        visitRoomSlabs(world, room, [&](dk2::MyMapElement &tile) { interiors += tile.fC == 0xFF; });
        return interiors;
    }

    unsigned roomFurniture(const dk2::CRoom &room, unsigned type, unsigned alternate = 0) {
        unsigned count = 0;
        SceneTags seen;
        for (unsigned tag = room.autoPlacedObjectList; tag;) {
            const auto *object = sceneObject<dk2::CObject>(tag, seen);
            if (!object) break;
            count += object->typeId == type || (alternate && object->typeId == alternate);
            tag = object->autoPlacedObjectNode.y;
        }
        return count;
    }
}

RoomCapacityMetrics aao::readRoomCapacity(const dk2::CWorld &world, const dk2::CRoom &room) {
    RoomCapacityMetrics service{boundedNativeCapacity(room.totalCapacity), boundedNativeCapacity(room.usedCapacity)};
    switch (room.typeId) {
        case 1:
            service = {room.size, 0}; // storage slabs
            break;
        case 2:
            service = {};
            visitRoomSlabs(world, room, [&](dk2::MyMapElement &tile) {
                // 004E0370 rejects a slab already holding a lair-type object.
                bool bed = false;
                visitSlabObjects(tile, [&](const dk2::CObject &object) {
                    bed |= object.typeObj && (object.typeObj->flags & 0x20) != 0;
                });
                const auto *nav = world.cmap.pNavigationSystem;
                if (bed || (nav && nav->opened && nav->map.mapBuf &&
                    nav->map.width == world.cmap.width && nav->map.height == world.cmap.height &&
                    !(nav->map.mapBuf[&tile - world.cmap.mapElements] & 8))) ++service.capacity;
                service.used += bed;
            });
            break;
        case 4:
            service = {std::min(36u, unsigned(room.size) / 6u), 0, roomFurniture(room, 35)};
            {
                SceneTags seen;
                for (unsigned tag = room.objectList; tag;) {
                    const auto *object = sceneObject<dk2::CObject>(tag, seen);
                    if (!object) break;
                    service.used += object->typeId == 9;
                    tag = object->roomNode.y;
                }
            }
            break;
        case 6:
            // 004E1AC0 searches eligible slabs, with two room-associated book/object slots per slab.
            service = {0, 0, roomFurniture(room, 58, 64)};
            visitRoomSlabs(world, room, [&](dk2::MyMapElement &tile) {
                if (!tile.sub_454110()) return;
                service.capacity += 2;
                unsigned books = 0, other = 0;
                visitSlabObjects(tile, [&](const dk2::CObject &object) {
                    if (object.roomId == room.f0_tagId) {
                        books += object.typeId == 4;
                        other += object.typeId != 4 && object.typeObj && (object.typeObj->flags & 4);
                    }
                });
                service.used += std::min(2u, books + other);
                service.competing += std::min(2u - std::min(2u, books), other);
            });
            break;
        case 7:
            // 004F2FF0 accepts both native target types 0x1D and 0x0E.
            service = {roomFurniture(room, 29, 14), boundedNativeCapacity(room.usedCreatureCapacity)};
            break;
        case 10:
            service = {listedRoomFurniture(room), boundedNativeCapacity(room.usedCreatureCapacity),
                boundedNativeCapacity(room.usedObjectCapacity)};
            break;
        case 11:
            service = {roomInteriorTiles(world, room), boundedNativeCapacity(room.usedCreatureCapacity)};
            break;
        case 12:
            service = {roomFurniture(room, 8), boundedNativeCapacity(room.usedCreatureCapacity)};
            break;
        case 14:
            service = {roomInteriorTiles(world, room), boundedNativeCapacity(room.usedDeadBodyCapacity)};
            break;
        case 15:
            // 004D72D0 searches this room's first three catalog object types for gambling targets.
            service = {listedRoomFurniture(room, 3), 0, listedRoomFurniture(room, 6)};
            break;
        case 16:
            service = {roomInteriorTiles(world, room), boundedNativeCapacity(room.usedCreatureCapacity),
                boundedNativeCapacity(room.totalCapacity)};
            break;
    }
    return service;
}
