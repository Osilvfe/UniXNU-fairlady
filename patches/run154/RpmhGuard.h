#pragma once

extern "C" bool fairlady_rpmh_acquire();
extern "C" void fairlady_rpmh_release();

class FairladyRpmhGuard {
    bool held;
public:
    FairladyRpmhGuard() : held(fairlady_rpmh_acquire()) {}
    ~FairladyRpmhGuard() { if (held) fairlady_rpmh_release(); }
    explicit operator bool() const { return held; }
    FairladyRpmhGuard(const FairladyRpmhGuard &) = delete;
    FairladyRpmhGuard &operator=(const FairladyRpmhGuard &) = delete;
};
