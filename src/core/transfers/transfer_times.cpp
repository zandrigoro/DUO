#include "duo/core/transfers/transfer_times.h"

#include <cstdlib>

namespace duo::core {

namespace {

qint64 stepMs(TimePrecision precision)
{
    switch (precision) {
    case TimePrecision::Fat:
        return 2000;
    case TimePrecision::ExFat:
        return 10;
    case TimePrecision::Fine:
        break;
    }
    return 1;
}

} // namespace

TimePrecision timePrecisionOf(const QString &fileSystemType)
{
    const QString type = fileSystemType.toLower();
    if (type == QLatin1String("exfat"))
        return TimePrecision::ExFat;
    if (isFat32(type))
        return TimePrecision::Fat;
    return TimePrecision::Fine;
}

TimePrecision coarser(TimePrecision a, TimePrecision b)
{
    return static_cast<int>(a) >= static_cast<int>(b) ? a : b;
}

bool isFat32(const QString &fileSystemType)
{
    const QString type = fileSystemType.toLower();
    return type == QLatin1String("fat") || type == QLatin1String("fat12")
           || type == QLatin1String("fat16") || type == QLatin1String("fat32")
           || type == QLatin1String("vfat") || type == QLatin1String("msdos")
           || type == QLatin1String("umsdos");
}

int compareTimes(const QDateTime &a, const QDateTime &b, TimePrecision precision)
{
    const qint64 difference = a.toMSecsSinceEpoch() - b.toMSecsSinceEpoch();
    if (std::llabs(difference) < stepMs(precision))
        return 0;
    return difference < 0 ? -1 : 1;
}

bool isHourShift(const QDateTime &a, const QDateTime &b, TimePrecision precision)
{
    if (precision == TimePrecision::Fine)
        return false;
    const qint64 difference = std::llabs(a.toMSecsSinceEpoch() - b.toMSecsSinceEpoch());
    return std::llabs(difference - 3600 * 1000) < stepMs(precision);
}

} // namespace duo::core
