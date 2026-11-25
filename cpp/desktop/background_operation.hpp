// SPDX-License-Identifier: MIT
#pragma once
#include <QDialog>
#include <QProgressBar>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <future>
#include <type_traits>
#include <utility>

namespace deintunes::desktop::qt {
namespace detail {
class BackgroundOperationDialog final : public QDialog {
public:
    using QDialog::QDialog;
    // A database transaction must finish before its caller and captured inputs
    // are released. Escape and window-close must not abandon a running write.
    void reject() override {}
};
}

// The operation owns no UI objects. Its result (or exception) returns on the
// calling GUI thread, while the modal event loop continues painting and playback.
template <typename Operation>
std::invoke_result_t<Operation> run_background_operation(
    QWidget* parent, const QString& title, Operation operation) {
    detail::BackgroundOperationDialog progress(parent);
    progress.setObjectName(QStringLiteral("backgroundOperationDialog"));
    progress.setWindowTitle(title);
    progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
    progress.setMinimumWidth(320);
    auto* layout = new QVBoxLayout(&progress);
    auto* bar = new QProgressBar(&progress);
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    layout->addWidget(bar);
    auto task = std::async(std::launch::async, std::move(operation));
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &progress, [&] {
        if (task.wait_for(std::chrono::seconds(0)) == std::future_status::ready) progress.accept();
    });
    poll.start(25);
    progress.exec();
    return task.get();
}
}
