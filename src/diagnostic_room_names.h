// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
#pragma once

#include <dk2/room_type.h>

namespace aao {
    inline const char *diagnosticRoomName(unsigned id) {
        // The native Lair and Train state handlers query room types 2 and 7.
        if (id == CRoom_typeId_unk_2) return "Lair";
        if (id == CRoom_typeId_unk_7) return "TrainingRoom";
        return CRoom_typeId_toString(id);
    }
}
