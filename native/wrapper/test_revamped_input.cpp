#include "../third_party/Butterscotch/src/revamped_input.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
    RunnerKeyboardState kb = {};
    RunnerGamepadState pads = {};
    ReVampedInput input = {};
    auto tick = [&]() { ReVampedInput_update(&input, &kb, &pads); };

    tick(); assert(input.held == 0 && input.pressed == 0);
    kb.keyDown[VK_RIGHT] = true; kb.keyPressed[VK_RIGHT] = true;
    tick(); assert(input.held == CV_RIGHT && input.pressed == CV_RIGHT);
    // Even a repeated OS keydown must not become another press.
    tick(); assert(input.held == CV_RIGHT && input.pressed == 0);
    kb.keyDown[VK_RIGHT] = false; kb.keyPressed[VK_RIGHT] = false;
    tick(); assert(input.held == 0 && input.released == CV_RIGHT);
    tick(); assert(input.held == 0 && input.released == 0);
    kb.keyDown[VK_LEFT] = true;
    tick(); assert(input.held == CV_LEFT && input.pressed == CV_LEFT);
    kb.keyDown[VK_RIGHT] = true;
    tick(); assert(input.held == 0); // opposing directions neutral
    kb.keyDown[VK_LEFT] = false;
    tick(); assert(input.held == CV_RIGHT);
    kb.keyDown['D'] = true;
    tick(); assert(input.pressed == 0);
    kb.keyDown[VK_RIGHT] = false;
    tick(); assert(input.held == CV_RIGHT && input.released == 0);
    kb = {}; tick(); assert(input.held == 0); // focus loss clears movement

    // A long confirm crosses any number of rooms without generating more taps.
    kb.keyDown[VK_ENTER] = true;
    tick(); assert(input.pressed == (CV_ATTACK | CV_ACCEPT));
    for (int i = 0; i < 90; ++i) { tick(); assert(input.pressed == 0); }
    kb = {}; tick(); assert(input.held == 0);
    kb.keyPressed[VK_SPACE] = true; // complete tap between frames
    tick(); assert(input.pressed == (CV_JUMP | CV_ACCEPT));
    assert(input.held == 0 && input.released == (CV_JUMP | CV_ACCEPT));
    kb = {}; tick();
    kb.keyDown[VK_DOWN] = true;
    tick(); assert(input.held == CV_DOWN);
    kb = {}; tick(); assert(input.held == 0 && input.released == CV_DOWN);
    kb.keyDown[VK_RSHIFT] = true;
    tick(); assert(input.held == CV_SUBWEAPON);
    kb = {}; kb.keyDown[VK_LSHIFT] = true;
    tick(); assert(input.held == CV_AIM);
    kb = {}; tick();

    pads.slots[0].connected = true;
    pads.slots[0].axisValue[0] = 0.2f; pads.slots[0].axisValue[1] = -0.2f;
    tick(); assert(input.held == 0); // neutral stick drift
    pads.slots[0].axisValue[0] = -0.8f;
    tick(); assert(input.held == CV_LEFT && input.pressed == CV_LEFT);
    tick(); assert(input.pressed == 0);
    pads.slots[0].axisValue[0] = 0.8f;
    tick(); assert(input.held == CV_RIGHT && input.released == CV_LEFT);
    pads.slots[0].axisValue[0] = 0;
    pads.slots[0].buttonDown[0] = true;
    tick(); assert(input.held == (CV_JUMP | CV_ACCEPT));
    pads = {}; tick(); assert(input.held == 0); // unplug releases buttons
    puts("PASS: direction, release, repeat, aliases, focus, confirm, fast tap, crouch, modifiers, gamepad/deadzone");
}
