#pragma once
void proceedUpdate();
namespace C3Update {
bool beforeBoot();
bool startTrial();
bool trialPending();
void finishTrial(bool healthy);
}  // namespace C3Update
