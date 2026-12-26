// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
//
// The module "aao": what AAO's sources use of Flame itself.
//
// AAO is compiled inside Flame and uses two things of Flame that are not game functions: Flame's logger and
// Flame's option registry. Flame.dll exports neither. Each is defined here with the same name, on top of the
// host table, so that AAO's sources stay unchanged.
// (The name tables AAO uses are source files of Flame without game functions; CMakeLists.txt compiles them in.)
//

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include <patches/logging.h>
#include <tools/flame_config.h>

#include "services.h"

extern "C" const FlameModuleInfo flame_module;

namespace {

    void logAt(uint32_t level, const char *format, va_list arguments) {
        char text[1200];
        vsnprintf(text, sizeof(text), format, arguments);
        if(flame_host) flame_host->log_at(&flame_module, level, text);
    }

    // AAO's options of Flame, as AAO's sources define them: define_flame_option objects, made before init.
    struct Defined {
        const char *path;
        flame_config::flame_value *value;
    };
    Defined defined[8];
    unsigned definedCount = 0;

}

// ---- Flame's logger (patches/logging.h) ----
void patch::log::dbg(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    logAt(FLAME_LOG_DEBUG, format, arguments);
    va_end(arguments);
}

void patch::log::err(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    logAt(FLAME_LOG_ERROR, format, arguments);
    va_end(arguments);
}

// ---- Flame's option registry (tools/flame_config.h) ----
// AAO's source says "aao:diagnostics"; the module declares the option "diagnostics" (module.cpp), which Flame
// keeps as modules:aao:diagnostics. Until init the value is the default.
void flame_config::_register_flame_option(const char *path, OptionGroup, const char *, flame_value &&defaultValue, flame_value &value) {
    value = std::move(defaultValue);
    if(definedCount < sizeof(defined) / sizeof(defined[0])) defined[definedCount++] = {path, &value};
}

void services::start(const FlameHost *host) {
    for(unsigned i = 0; i < definedCount; ++i) {
        const char *name = strrchr(defined[i].path, ':');
        name = name ? name + 1 : defined[i].path;
        flame_config::flame_value &value = *defined[i].value;
        int32_t number = 0;
        if(value.ty == flame_config::VT_Boolean && host->option_get(&flame_module, name, FLAME_OPTION_BOOL, &number, sizeof(number))) {
            value = flame_config::flame_value(number != 0);
        }
    }
}
