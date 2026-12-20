// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <bitset>
#include <iterator>
#include <dk2/entities/CTag.h>
#include <dk2_globals.h>

namespace aao {
    constexpr size_t sceneSize = std::size(dk2::sceneObjects);
    using SceneTags = std::bitset<sceneSize>;

    template <class T>
    const T *sceneObject(unsigned tag) {
        if (!tag || tag >= sceneSize || !dk2::sceneObjectsPresent[tag]) return nullptr;
        const auto *object = dk2::sceneObjects[tag];
        if (!object || object->f0_tagId != tag || object->getVtbl() != T::vftable) return nullptr;
        return static_cast<const T *>(object);
    }

    template <class T>
    const T *sceneObject(unsigned tag, SceneTags &visited) {
        if (tag >= sceneSize || visited.test(tag)) return nullptr;
        const auto *object = sceneObject<T>(tag);
        if (object) visited.set(tag);
        return object;
    }
}
