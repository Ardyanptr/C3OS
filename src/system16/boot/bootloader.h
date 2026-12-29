#pragma once
#include <Arduino.h>
#include <U8g2lib.h>

enum BootMode { BL_BOOT_NORMAL = 0, BL_BOOT_RECOVERY, BL_BOOT_DFU, BL_BOOT_RCPM, BL_BOOT_COUNT };

class BootloaderUI {
   public:
    explicit BootloaderUI(U8G2* screen) : display(screen) {}
    // Zero disables automatic boot, e.g. after returning from the console.
    BootMode showMenu(uint16_t autoBootSeconds = 5);

   private:
    U8G2* display;
    void updateUI(int selected, unsigned seconds);
};
