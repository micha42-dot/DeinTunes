// SPDX-License-Identifier: MIT
// Device discovery: only a root that carries iPod_Control/iTunes/iTunesDB is a
// device. The scan reports, it never opens or writes a database.
#include "device_scan.hpp"
#include <QDir>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void create_database(const QString& root) {
    require(QDir().mkpath(root + "/iPod_Control/iTunes"), "cannot create the device tree");
    QFile database(root + "/iPod_Control/iTunes/iTunesDB");
    require(database.open(QIODevice::WriteOnly), "cannot create the database file");
    database.write("mhbd", 4);
}

void checks() {
    const auto root = QDir::tempPath() + "/deintunes-device-scan";
    QDir(root).removeRecursively();
    QDir().mkpath(root);
    const auto device = root + "/IPOD";
    const auto other = root + "/DATA";
    create_database(device);
    require(QDir().mkpath(other), "cannot create the plain volume");

    // ── Only the marked root is a device, and the order is kept. ──
    const std::vector<std::filesystem::path> roots{QDir(other).absolutePath().toStdString(),
                                                   QDir(device).absolutePath().toStdString(),
                                                   (root + "/missing").toStdString()};
    const auto found = scan_ipod_roots(roots);
    require(found.size() == 1, "the scan reported the wrong number of devices");
    require(found[0].root.filename().string() == "IPOD", "the scan reported the wrong root");
    require(found[0].database.filename().string() == "iTunesDB", "the database path is wrong");
    require(found[0].database.parent_path().filename().string() == "iTunes", "the database is not below iTunes");

    // ── A bare iTunesDB without the iPod_Control tree is not a device. ──
    const auto loose = root + "/LOOSE";
    require(QDir().mkpath(loose + "/iTunes"), "cannot create the loose tree");
    {
        QFile database(loose + "/iTunes/iTunesDB");
        require(database.open(QIODevice::WriteOnly), "cannot create the loose database");
        database.write("mhbd", 4);
    }
    require(scan_ipod_roots({QDir(loose).absolutePath().toStdString()}).empty(),
            "a loose database without iPod_Control was taken for a device");

    // ── An empty list and duplicate roots behave. ──
    require(scan_ipod_roots({}).empty(), "an empty scan reported a device");
    require(scan_ipod_roots({QDir(device).absolutePath().toStdString(),
                             QDir(device).absolutePath().toStdString()})
                .size() == 2,
            "duplicate roots were not reported twice");

    // The real machine scan must not throw and must return only valid entries.
    for (const auto& entry : scan_for_ipods())
        require(std::filesystem::is_regular_file(entry.database), "the machine scan reported a missing database");

    QDir(root).removeRecursively();
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated device discovery: marker file, order, loose and duplicate roots\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
