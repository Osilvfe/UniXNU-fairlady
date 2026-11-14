#pragma once
#include <IOKit/IOTypes.h>
#include "GmuClockSeq.h"

IOReturn FairladyGmuClockInitialize(const FairladyGmuRailsReport &rails, FairladyGmuClockReport *report);
