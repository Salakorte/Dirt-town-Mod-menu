#pragma once
namespace input {
using KeyHandler=bool(*)(int scancode,bool pressed,bool repeated);
bool install(KeyHandler handler);
void capture(bool active,void* window);
}

