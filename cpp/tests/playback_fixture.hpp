// SPDX-License-Identifier: MIT
#pragma once
#include <QDataStream>
#include <QFile>
#include <stdexcept>

namespace playback_fixture {
inline void write_silent_wav(const QString& filename, int seconds) {
    QFile file(filename);
    if (!file.open(QIODevice::WriteOnly)) throw std::runtime_error("Cannot write WAV fixture");
    const QByteArray pcm(44100 * 2 * seconds, '\0');
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + pcm.size());
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(44100)
           << quint32(88200) << quint16(2) << quint16(16);
    stream.writeRawData("data", 4);
    stream << quint32(pcm.size());
    stream.writeRawData(pcm.constData(), pcm.size());
    if (stream.status() != QDataStream::Ok) throw std::runtime_error("Incomplete WAV fixture");
}
}
