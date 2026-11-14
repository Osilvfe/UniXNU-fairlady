#pragma once
#include <IOKit/IOTypes.h>
#include "GmuRailsSeq.h"
#include "GmuBusSeq.h"

IOReturn FairladyGmuRailsInitialize(FairladyGmuRailsReport *report);
IOReturn FairladyGmuBusInitialize(FairladyGmuBusReport *report);
