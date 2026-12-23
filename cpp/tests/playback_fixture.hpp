// SPDX-License-Identifier: MIT
#pragma once
#include <QDataStream>
#include <QFile>
#include <stdexcept>
#ifdef _WIN32
#include <qt_windows.h>
#include <mmsystem.h>
#include <iostream>
#endif

namespace playback_fixture {
#ifdef _WIN32
// MCI playback needs an actual output endpoint. A headless runner with
// none cannot exercise these two integration tests, even with silent WAVs.
inline bool has_audio_output() {
    if (waveOutGetNumDevs() != 0) return true;
    std::cerr << "Skipping real MCI playback: Windows reports no audio output devices.\n";
    return false;
}
#endif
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
