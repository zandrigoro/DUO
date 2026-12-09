#pragma once

#include <QDateTime>
#include <QString>

namespace duo::core {

// How finely a file system keeps modification times (docs/design/transfer-pitfalls.md, A4):
// FAT 2 s, exFAT 10 ms, the others (NTFS 100 ns, ext4 and APFS 1 ns) finer than the
// millisecond that QDateTime holds. A file copied to a USB stick and back comes back up to
// 2 s "older"; the "same file" rule and "Новіші з двох" compare to the coarser of the two
// volumes.
enum class TimePrecision { Fine, ExFat, Fat };

// From the name the OS gives the file system ("FAT32", "vfat", "msdos", "exFAT"…).
TimePrecision timePrecisionOf(const QString &fileSystemType);
// The coarser of the two: the one that decides.
TimePrecision coarser(TimePrecision a, TimePrecision b);
// FAT and FAT32 (not exFAT): no file of 4 GiB or more fits (A5).
bool isFat32(const QString &fileSystemType);

// -1 when `a` is older, 0 the same time, 1 newer: times less than the precision apart are the
// same time (FAT: under 2 s; exFAT: under 10 ms; finer: the same millisecond).
int compareTimes(const QDateTime &a, const QDateTime &b, TimePrecision precision);
// FAT and exFAT keep local time: after a daylight-saving change the same file can be exactly
// one hour (to the precision) apart. Such a pair is never taken as "the same" or replaced as
// "newer" by itself; the user decides.
bool isHourShift(const QDateTime &a, const QDateTime &b, TimePrecision precision);

} // namespace duo::core
