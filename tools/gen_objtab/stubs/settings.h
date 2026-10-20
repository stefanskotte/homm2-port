#pragma once
/* Stub for the generator: fheroes2 Settings, as far as mp2.cpp uses it. */
class Settings
{
public:
    static Settings & Get()
    {
        static Settings s;
        return s;
    }
    bool isPriceOfLoyaltySupported() const
    {
        return true;
    }
};
