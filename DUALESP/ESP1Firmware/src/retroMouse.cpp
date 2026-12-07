#include <Arduino.h>
#include <fabgl.h>
#include "interface.h"
#include "retroMouse.h"

void retroMouse::initialize()
{
    PS2Controller.begin(PS2Preset::MousePort0);
    setArea(DEFAULT_MOUSE_WIDTH, DEFAULT_MOUSE_HEIGHT);
}

// Make FabGL track an absolute position within width x height, and queue
// every update so wheel movement between reads isn't lost.
// Changing the area moves the position to its center.
void retroMouse::setArea(int width, int height)
{
    if (width < 1 || height < 1)
        return;
    fabgl::Mouse *mouse = PS2Controller.mouse();
    if (mouse != NULL)
        mouse->setupAbsolutePositioner(width, height, true);
}

void retroMouse::getMouse()
{
    MouseStatus status;
    int wheel = 0;

    fabgl::Mouse *mouse = PS2Controller.mouse();
    if (mouse != NULL)
    {
        // add up the wheel movement since the last read, emptying the queue
        while (mouse->availableStatus() > 0)
            wheel += mouse->getNextStatus(0).wheelDelta;
        // position and buttons as they are now
        status = mouse->status();
    }
    if (wheel > 127)
        wheel = 127;
    if (wheel < -128)
        wheel = -128;

    queueByte(status.buttons.left);
    queueByte(status.buttons.middle);
    queueByte(status.buttons.right);
    queueByte((int8_t)wheel);
    queueByte(getLowByte(status.X));
    queueByte(getHighByte(status.X));
    queueByte(getLowByte(status.Y));
    queueByte(getHighByte(status.Y));
}

int8_t retroMouse::getLowByte(int16_t value)
{
    return value & 255;
}
int8_t retroMouse::getHighByte(int16_t value)
{
    return value >> 8;
}
