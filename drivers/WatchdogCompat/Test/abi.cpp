#include <cassert>
#include "../WatchdogCompatABI.h"

using NativeWatchdogABI::MethodDecision;
using NativeWatchdogABI::MethodShape;
using NativeWatchdogABI::OpenDecision;

int main()
{
    assert(NativeWatchdogABI::decideOpen(true, 1, true) == OpenDecision::Allowed);
    assert(NativeWatchdogABI::decideOpen(false, 1, true) == OpenDecision::MissingOutput);
    assert(NativeWatchdogABI::decideOpen(true, 0, true) == OpenDecision::WrongType);
    assert(NativeWatchdogABI::decideOpen(true, 1, false) == OpenDecision::NotAdministrator);

    MethodShape valid = {0, 0, 1, 0, 0, true, false, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::MonitoringDisabled);
    for (uint32_t selector = 1; selector < 10; ++selector) {
        valid.selector = selector;
        assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::UnsupportedSelector);
    }
    valid = {0, 1, 1, 0, 0, true, false, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
    valid = {0, 0, 0, 0, 0, true, false, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
    valid = {0, 0, 1, 0, 0, false, false, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
    valid = {0, 0, 1, 1, 0, true, false, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
    valid = {0, 0, 1, 0, 1, true, false, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
    valid = {0, 0, 1, 0, 0, true, true, false};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
    valid = {0, 0, 1, 0, 0, true, false, true};
    assert(NativeWatchdogABI::decideMethod(valid) == MethodDecision::BadArguments);
}
