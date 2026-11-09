// SPDX-License-Identifier: MIT
#include "local_player.hpp"
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <stdexcept>

using deintunes::desktop::qt::LocalPlayer;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    try {
        QTemporaryDir directory; require(directory.isValid(), "Cannot create playback test directory");
        const auto filename = directory.filePath(QStringLiteral("Lautstärkeprüfung.wav"));
        QFile file(filename); require(file.open(QIODevice::WriteOnly), "Cannot write real WAV fixture");
        const QByteArray pcm(44100 * 2 * 5, '\0'); // Five seconds of actual silent PCM.
        QDataStream stream(&file); stream.setByteOrder(QDataStream::LittleEndian);
        stream.writeRawData("RIFF", 4); stream << quint32(36 + pcm.size()); stream.writeRawData("WAVEfmt ", 8);
        stream << quint32(16) << quint16(1) << quint16(1) << quint32(44100) << quint32(88200) << quint16(2) << quint16(16);
        stream.writeRawData("data", 4); stream << quint32(pcm.size()); stream.writeRawData(pcm.data(), pcm.size()); file.close();
        LocalPlayer player;
        require(player.set_volume(0), "Cannot prepare muted playback");
        const auto path = std::filesystem::path(filename.toStdWString());
        require(player.start(path), "Windows could not play the real WAV file");
        require(player.active() && player.volume_supported(), "Real MCI device exposes no volume control");
        const auto check_volume = [&](int target) {
            require(player.set_volume(target), "Windows refused the player volume");
            const auto actual = player.device_volume();
            if (actual) std::cout << "MCI volume readback " << target << " -> " << *actual << '\n';
            // Intermediate levels can be quantized by the MPEG driver.
            // Mute and nominal must be exact; intermediate levels allow 1%.
            require(actual && std::abs(*actual - target) <= ((target == 0 || target == 1000) ? 0 : 10),
                    "MCI volume readback differs from the requested level");
        };
        check_volume(0); check_volume(250); check_volume(700); check_volume(1000);
        player.pause(true); require(!player.playing(), "Pause failed");
        check_volume(350); require(!player.playing(), "Changing volume resumed a paused file");
        require(player.start(path, 1000), "Seeking/reopening the real file failed");
        require(player.device_volume() && std::abs(*player.device_volume() - 350) <= 10, "Seeking lost the volume");
        player.stop(); require(!player.volume_supported() && !player.device_volume(), "Closed player claims an active volume device");
        require(player.start(path), "Restart failed");
        require(player.device_volume() && std::abs(*player.device_volume() - 350) <= 10, "Restart lost the volume");
        player.stop();
        require(!player.start(path.parent_path() / "missing.mp3"), "A missing file was accepted");
        std::cout << "Validated actual Windows playback, volume readback, pause, seek and restart\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
