#pragma once

namespace IntegratedMagic::Config {

    // A global modifier key that gates a range of slots. When held, only slots inside its
    // range respond (and slots outside are frozen); multiple modifiers AND together.
    struct ModifierBinding {
        int code = -1;        // keyboard scancode / gamepad button index; -1 = unused
        int rangeStart = -1;  // inclusive slot index; -1 = whole HUD
        int rangeEnd = -1;    // inclusive slot index; -1 = whole HUD
    };

}  // namespace IntegratedMagic::Config
