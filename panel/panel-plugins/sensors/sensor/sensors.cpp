// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sensors.h"
#include <QtCore/QDebug>

std::vector<Chip> *Sensors::mDetectedChips = nullptr;
int Sensors::mInstanceCounter = 0;
bool Sensors::mSensorsInitialized = false;

Sensors::Sensors()
{
    // Increase instance counter
    ++mInstanceCounter;

    if (!mSensorsInitialized && sensors_init(nullptr) == 0)
    {
        // Sensors initialized
        mSensorsInitialized = true;
        mDetectedChips = new std::vector<Chip>;

        sensors_chip_name const * chipName;
        int chipNr = 0;
        while ((chipName = sensors_get_detected_chips(nullptr, &chipNr)) != nullptr)
        {
            mDetectedChips->push_back(chipName);
        }

        qDebug() << "lm_sensors library initialized";
    }
}

Sensors::~Sensors()
{
    // Decrease instance counter
    --mInstanceCounter;

    if (mInstanceCounter == 0 && mSensorsInitialized)
    {
        delete mDetectedChips;
        mDetectedChips = nullptr;
        mSensorsInitialized = false;
        sensors_cleanup();

        qDebug() << "lm_sensors library cleanup";
    }
}

const std::vector<Chip>& Sensors::getDetectedChips() const
{
    if (!mDetectedChips)
    {
        static const std::vector<Chip> empty;
        return empty;
    }
    return *mDetectedChips;
}

