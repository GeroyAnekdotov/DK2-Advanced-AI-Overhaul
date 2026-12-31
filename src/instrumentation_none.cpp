// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// A build without development instrumentation: every hook of instrumentation.h is empty and answers the native value.
#include "instrumentation.h"

aao::RunStart aao::runnerStart(dk2::CFrontEndComponent &) { return RunStart::Native; }
const char *aao::runnerInstance(const char *native) { return native; }
unsigned aao::runnerProcessors(unsigned native) { return native; }
bool aao::runnerDisplay(IDirectDraw **) { return false; }
bool aao::runnerDisplays(int (__stdcall *)(_GUID *, char *, char *, void *), void *) { return false; }
void aao::runnerMoment(const char *) {}

bool aao::runnerActive() { return false; }
bool aao::runnerUnseen() { return false; }
int aao::runnerShowCommand(int native) { return native; }
void aao::runnerFrontEnd(dk2::CFrontEndComponent &) {}
void aao::runnerBeginMatch() {}
bool aao::runnerLoop() { return false; }
bool aao::runnerExtraTick(dk2::MyGameSession &, dk2::GameActionCtx &) { return false; }
void aao::runnerWorldTick(dk2::CWorld &) {}
bool aao::runnerSkipsFrame() { return false; }
bool aao::runnerEndMatch() { return false; }

void aao::noteHandDropTry(const dk2::CPlayer &) {}
void aao::noteHandDrop(const dk2::CPlayer &) {}

void aao::instrument::matchBegins() {}
void aao::instrument::tickBegins(const dk2::MyComputerPlayer &, unsigned char) {}
void aao::instrument::tickBoundary(const dk2::MyComputerPlayer &, unsigned, unsigned char, unsigned) {}
void aao::instrument::tickEnds(const dk2::MyComputerPlayer &, unsigned char) {}
void aao::instrument::tickCounterMoved(const dk2::MyComputerPlayer &, int) {}
void aao::instrument::armyReadyForTraining(const dk2::MyComputerPlayer &) {}
void aao::instrument::trainingGate(const dk2::MyComputerPlayer &, uint16_t, uint8_t, work::Gate) {}
void aao::instrument::impSent(const dk2::MyComputerPlayer &, uint16_t, uint16_t, int, int) {}
