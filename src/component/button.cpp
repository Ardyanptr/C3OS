#include <Arduino.h>
#include "button.h"

void detachCallback() {
    // Single clicks fire on the next tick. Double-click screens opt in locally.
    btnUp.setClickTicks(0);
    btnDown.setClickTicks(0);
    btnOK.setClickTicks(0);
    btnAction.setClickTicks(0);

    btnUp.attachClick([]() {});
    btnUp.attachDoubleClick([]() {});
    btnUp.attachMultiClick([]() {});
    btnUp.attachLongPressStart([]() {});
    btnUp.attachLongPressStop([]() {});

    btnDown.attachClick([]() {});
    btnDown.attachDoubleClick([]() {});
    btnDown.attachMultiClick([]() {});
    btnDown.attachLongPressStart([]() {});
    btnDown.attachLongPressStop([]() {});

    btnOK.attachClick([]() {});
    btnOK.attachDoubleClick([]() {});
    btnOK.attachMultiClick([]() {});
    btnOK.attachLongPressStart([]() {});
    btnOK.attachLongPressStop([]() {});

    btnAction.attachClick([]() {});
    btnAction.attachDoubleClick([]() {});
    btnAction.attachMultiClick([]() {});
    btnAction.attachLongPressStart([]() {});
    btnAction.attachLongPressStop([]() {});
}