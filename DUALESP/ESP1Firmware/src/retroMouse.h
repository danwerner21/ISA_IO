#pragma once
#include <Arduino.h>
#include <fabgl.h>

// Area the mouse position is kept within until the host sets one.
// Matches ESP0's default display resolution (640x384).
#define DEFAULT_MOUSE_WIDTH 640
#define DEFAULT_MOUSE_HEIGHT 384

class retroMouse
{
public:
    void getMouse();
    void initialize();
    void setArea(int width, int height);

private:
    fabgl::PS2Controller PS2Controller;

    int8_t getLowByte(int16_t value);
    int8_t getHighByte(int16_t value);
};
