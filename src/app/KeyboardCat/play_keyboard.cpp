#include <Arduino.h>
#include "play_keyboardcat.h"

int tempo = 160;
int buzzer = 6;

int melody[] = {

    // Keyboard cat
    // Score available at https://musescore.com/user/142788/scores/147371

    REST,    1,  REST,    1,  NOTE_C4, 4,  NOTE_E4, 4,  NOTE_G4, 4, NOTE_E4, 4, NOTE_C4, 4,
    NOTE_E4, 8,  NOTE_G4, -4, NOTE_E4, 4,  NOTE_A3, 4,  NOTE_C4, 4, NOTE_E4, 4, NOTE_C4, 4,
    NOTE_A3, 4,  NOTE_C4, 8,  NOTE_E4, -4, NOTE_C4, 4,  NOTE_G3, 4, NOTE_B3, 4, NOTE_D4, 4,
    NOTE_B3, 4,  NOTE_G3, 4,  NOTE_B3, 8,  NOTE_D4, -4, NOTE_B3, 4,

    NOTE_G3, 4,  NOTE_G3, 8,  NOTE_G3, -4, NOTE_G3, 8,  NOTE_G3, 4, NOTE_G3, 4, NOTE_G3, 4,
    NOTE_G3, 8,  NOTE_G3, 4,  NOTE_C4, 4,  NOTE_E4, 4,  NOTE_G4, 4, NOTE_E4, 4, NOTE_C4, 4,
    NOTE_E4, 8,  NOTE_G4, -4, NOTE_E4, 4,  NOTE_A3, 4,  NOTE_C4, 4, NOTE_E4, 4, NOTE_C4, 4,
    NOTE_A3, 4,  NOTE_C4, 8,  NOTE_E4, -4, NOTE_C4, 4,  NOTE_G3, 4, NOTE_B3, 4, NOTE_D4, 4,
    NOTE_B3, 4,  NOTE_G3, 4,  NOTE_B3, 8,  NOTE_D4, -4, NOTE_B3, 4,

    NOTE_G3, -1,

};

int notes = sizeof(melody) / sizeof(melody[0]) / 2;
int wholenote = (60000 * 4) / tempo;

int divider = 0, noteDuration = 0;

void run_keyboarcat() {
    for (int thisNote = 0; thisNote < notes * 2; thisNote = thisNote + 2) {
        divider = melody[thisNote + 1];
        if (divider > 0) {
            noteDuration = (wholenote) / divider;
        } else if (divider < 0) {
            noteDuration = (wholenote) / abs(divider);
            noteDuration *= 1.5;
        }

        tone(buzzer, melody[thisNote], noteDuration * 0.9);
        delay(noteDuration);
        noTone(buzzer);
    }

    return;
}