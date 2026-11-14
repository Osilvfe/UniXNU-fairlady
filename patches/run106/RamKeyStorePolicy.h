#ifndef FAIRLADY_RAM_KEYSTORE_POLICY_H
#define FAIRLADY_RAM_KEYSTORE_POLICY_H

static inline bool fairlady_ram_keystore_allowed(unsigned requested, unsigned persistent,
                                                unsigned ephemeral, int stage, int status, int readonly)
{
    return requested == 1 && persistent == 0 && ephemeral == 1 &&
           stage == 4 && status == 0 && readonly == 0;
}

#endif
