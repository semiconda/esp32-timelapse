// Serial console over the USB cable: the same API as the web app (SPEC §5), for tests from a PC that cannot
// join the camera's Wi-Fi. One command per line; answers framed by ">>> cmd" and "<<< code"; photos and logs
// as base64 between "BEGIN name size" and "END". Type "help" for the list.
#pragma once

void consoleLoop();  // reads pending input, runs complete lines; called from loop()
