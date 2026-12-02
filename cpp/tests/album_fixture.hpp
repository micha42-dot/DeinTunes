// SPDX-License-Identifier: MIT
#pragma once
#include "host_index_fixture.hpp"
#include <QBuffer>
#include <QFile>
#include <QImage>

namespace album_fixture {
inline const std::vector<host_fixture::Entry> tracks {
    {"Abfahrt", "Westend", "Nachtzug", "Electronic", 187000},
    {"Blaue Stunde", "Westend", "Nachtzug", "Electronic", 242000},
    {"Fernlicht", "Westend", " Nachtzug ", "Electronic", 203000},
    {"Morgenstraße", "Westend", "Nachtzug", "Electronic", 259000},
    {"Abfahrt (Live)", "Westend Ensemble", "Nachtzug – Live", "Electronic Live", 280000},
    {"Fernlicht (Live)", "Westend Ensemble", "Nachtzug – Live", "Electronic Live", 251000},
    {"Spiegelung", "Lina Winter", "Stadt aus Glas", "Ambient", 218000},
};

inline void write_cover(const QString& file, const QImage& image) {
    QBuffer bytes;
    if (!bytes.open(QIODevice::WriteOnly) || !image.save(&bytes, "PNG"))
        throw std::runtime_error("Cannot encode cover fixture");
    const auto syncsafe = [](qsizetype value) {
        QByteArray size;
        for (const int shift : {21, 14, 7, 0}) size.append(static_cast<char>((value >> shift) & 0x7f));
        return size;
    };
    const auto picture = QByteArray("\0image/png\0\3\0", 13) + bytes.data();
    const auto frame = QByteArray("APIC") + syncsafe(picture.size()) + QByteArray(2, '\0') + picture;
    const auto tag = QByteArray("ID3\4\0\0", 6) + syncsafe(frame.size()) + frame;
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly) || out.write(tag) != tag.size())
        throw std::runtime_error("Cannot write embedded cover fixture");
}
}
