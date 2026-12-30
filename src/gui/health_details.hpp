#pragma once

#include <string>

namespace viewer {
struct DayNightCycle;
class PlayerHealth;
class PlayerInjury;

std::string percentagePoints(float fraction);
std::string woundPercentage(float fraction);
std::string painReliefLabel(const PlayerHealth* health);
std::string healthEffects(const PlayerHealth& health);
std::string healthRecovery(const PlayerHealth& health, const PlayerInjury& injury, const DayNightCycle& cycle);
std::string healthTreatmentStatus(const PlayerInjury& injury);
}
