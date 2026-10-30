#pragma once
#include <string>
#include "Shared/SpellType.h"

namespace IntegratedMagic {
    struct SpellSettings {
        ActivationMode mode{ActivationMode::Hold};
        bool autoAttack{true};
        // Custom icon binding. Empty = auto (file SVG override -> school classification).
        // "school:destruction_fire" = built-in school icon.
        // "atlas:<csvStem>/<IconName>" = icon from a loaded DDS+CSV atlas.
        std::string icon{};
    };
}