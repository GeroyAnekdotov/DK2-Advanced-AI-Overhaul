//
// The names of the room types. A file of its own, without a function of the game, so that a module
// can compile it in (as it can entities/entities_type.cpp).
//
#include "room_type.h"

const char *CRoom_typeId_toString(int ty) {
    switch (ty) {
#define _CRoom_typeId_toString(id, pascalName) case CRoom_typeId_##pascalName: return #pascalName;
        CRoom_types(_CRoom_typeId_toString)
    }
    return "Unknown";
}
