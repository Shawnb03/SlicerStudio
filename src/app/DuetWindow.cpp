// SlicerStudio - Duet 3 6HC (SBC mode) connection window: test, upload G-code, start print, status
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "DuetWindow.hpp"

#include "AppStyle.hpp"
#include "DuetClient.hpp"
#include "GCode.hpp"

#include <QComboBox>
#include <QFile>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include <json.hpp>

namespace {

std::string configPath() {
    return (std::filesystem::path(ss::ProfileStore::defaultDirectory()) / "duet.json").string();
}

std::string loadHost() {
    try {
        std::ifstream in(configPath(), std::ios::binary);
        if (!in) return "192.168.1.100";
        nlohmann::json j;
        in >> j;
        if (j.is_object() && j.contains("host") && j["host"].is_string()) {
            std::string s = j["host"].get<std::string>();
            if (!s.empty()) return s;
        }
    } catch (...) {
    }
    return "192.168.1.100";
}

void saveHost(const std::string& host) {
    try {
        std::filesystem::create_directories(ss::ProfileStore::defaultDirectory());
        nlohmann::json j;
        j["host"] = host;
        std::ofstream out(configPath(), std::ios::binary | std::ios::trunc);
        out << j.dump();
    } catch (...) {
    }
}

} // namespace

struct DuetWindow::Impl {
    DuetWindow* q = nullptr;
    std::function<std::pair<bool, std::string>()> prepareGcode;
    QLineEdit* hostBox = nullptr;
    QLineEdit* passwordBox = nullptr;
    QLabel* status = nullptr;
    QPushButton* testBtn = nullptr;
    QPushButton* uploadBtn = nullptr;
    QPushButton* printBtn = nullptr;
    QPushButton* stateBtn = nullptr;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);

    void setBusy(bool busy) {
        testBtn->setEnabled(!busy);
        uploadBtn->setEnabled(!busy);
        printBtn->setEnabled(!busy);
        stateBtn->setEnabled(!busy);
        hostBox->setEnabled(!busy);
        passwordBox->setEnabled(!busy);
    }

    // Runs one Duet action off the UI thread. action returns (ok, message).
    void run(const std::string& busyText,
        std::function<std::pair<bool, std::string>(ss::DuetClient&, const std::string& password)> action) {
        std::string host = hostBox->text().trimmed().toStdString();
        if (host.empty()) {
            status->setText(QStringLiteral("Enter the Duet host name or IP address first."));
            return;
        }
        saveHost(host);
        setBusy(true);
        status->setText(QString::fromStdString(busyText));
        std::string password = passwordBox->text().toStdString();
        auto aliveFlag = alive;
        DuetWindow* self = q;
        std::thread([self, aliveFlag, host, password, busyText, action]() {
            std::string message;
            try {
                ss::DuetClient client(host);
                message = action(client, password).second;
            } catch (const std::exception& ex) {
                message = std::string("Error: ") + ex.what();
            } catch (...) {
                message = "Error: unknown failure";
            }
            if (!aliveFlag->load()) return;
            QMetaObject::invokeMethod(self, [self, aliveFlag, message]() {
                if (!aliveFlag->load()) return;
                self->d->setBusy(false);
                self->d->status->setText(QString::fromStdString(message));
            }, Qt::QueuedConnection);
        }).detach();
    }
};

DuetWindow::DuetWindow(std::function<std::pair<bool, std::string>()> prepareGcode, QWidget* parent)
    : QDialog(parent), d(new Impl()) {
    d->q = this;
    d->prepareGcode = std::move(prepareGcode);
    setWindowTitle(QStringLiteral("Duet 3 6HC (SBC mode)"));
    setMinimumWidth(580);
    setStyleSheet(ssgui::appStyleSheet());

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(10);

    auto* hint = new QLabel(QStringLiteral(
        "Sends G-code to the Duet 3 6HC over the network with the RepRapFirmware HTTP API "
        "(the same API that Duet Web Control / the SBC uses). SlicerStudio slices the active plate "
        "first, writes a temporary G-code file, uploads it to 0:/gcodes and can start it with M32. "
        "Enter the IP address or host name of the Duet (or the SBC), for example 192.168.1.50 or duet.local."));
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto makeRow = [&](const QString& label, QWidget* editor) {
        auto* row = new QWidget();
        auto* lay = new QHBoxLayout(row);
        lay->setContentsMargins(0, 0, 0, 0);
        auto* lbl = new QLabel(label);
        lbl->setFixedWidth(150);
        lay->addWidget(lbl);
        lay->addWidget(editor, 1);
        return row;
    };

    d->hostBox = new QLineEdit(QString::fromStdString(loadHost()));
    d->hostBox->setPlaceholderText(QStringLiteral("192.168.1.50 or duet.local"));
    root->addWidget(makeRow(QStringLiteral("Duet host or IP:"), d->hostBox));

    d->passwordBox = new QLineEdit();
    d->passwordBox->setEchoMode(QLineEdit::Password);
    d->passwordBox->setPlaceholderText(QStringLiteral("Leave empty when no password is set"));
    root->addWidget(makeRow(QStringLiteral("Password (optional):"), d->passwordBox));

    auto* buttons = new QGridLayout();
    buttons->setHorizontalSpacing(8);
    buttons->setContentsMargins(0, 4, 0, 0);
    d->testBtn = new QPushButton(QStringLiteral("Test Connection"));
    d->uploadBtn = new QPushButton(QStringLiteral("Upload G-code"));
    d->printBtn = new QPushButton(QStringLiteral("Upload & Print"));
    d->stateBtn = new QPushButton(QStringLiteral("Print Status"));
    for (QPushButton* b : {d->testBtn, d->uploadBtn, d->printBtn, d->stateBtn}) {
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    d->testBtn->setToolTip(QStringLiteral("Connect and send M115 to read the firmware information."));
    d->uploadBtn->setToolTip(QStringLiteral("Slice, write the G-code file and upload it to 0:/gcodes on the Duet."));
    d->printBtn->setToolTip(QStringLiteral("Upload the G-code file and start the print with M32."));
    d->stateBtn->setToolTip(QStringLiteral("Read the print state (idle, printing, paused, ...)."));
    buttons->addWidget(d->testBtn, 0, 0);
    buttons->addWidget(d->uploadBtn, 0, 1);
    buttons->addWidget(d->printBtn, 0, 2);
    buttons->addWidget(d->stateBtn, 0, 3);
    root->addLayout(buttons);

    d->status = new QLabel(QStringLiteral("Ready. Enter the Duet address and select Test Connection."));
    d->status->setWordWrap(true);
    d->status->setMinimumHeight(44);
    d->status->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    root->addWidget(d->status);

    auto* close = new QPushButton(QStringLiteral("Close"));
    close->setMinimumWidth(84);
    auto* closeRow = new QHBoxLayout();
    closeRow->addStretch(1);
    closeRow->addWidget(close);
    root->addLayout(closeRow);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);

    connect(d->testBtn, &QPushButton::clicked, this, [this]() {
        d->run("Testing connection (M115)...", [](ss::DuetClient& c, const std::string& pw) {
            auto r = c.test(pw);
            if (r.first) return std::make_pair(true, std::string("Connection OK. ") + r.second);
            return r;
        });
    });
    connect(d->uploadBtn, &QPushButton::clicked, this, [this]() {
        auto prepare = d->prepareGcode;
        d->run("Slicing and uploading G-code...", [prepare](ss::DuetClient& c, const std::string& pw) -> std::pair<bool, std::string> {
            if (prepare) {
                auto g = prepare();
                if (!g.first) return g;
                auto conn = c.connect(pw);
                if (!conn.first) return conn;
                auto up = c.upload(g.second);
                if (!up.first) return up;
                return std::make_pair(true, std::string("Uploaded to ") + up.second + ".\nStart it from Duet Web Control, or use Upload & Print.");
            }
            return std::make_pair(false, std::string("No model is ready to slice."));
        });
    });
    connect(d->printBtn, &QPushButton::clicked, this, [this]() {
        auto prepare = d->prepareGcode;
        d->run("Slicing, uploading and starting the print...", [prepare](ss::DuetClient& c, const std::string& pw) -> std::pair<bool, std::string> {
            if (prepare) {
                auto g = prepare();
                if (!g.first) return g;
                auto conn = c.connect(pw);
                if (!conn.first) return conn;
                auto up = c.uploadAndPrint(g.second);
                if (!up.first) return up;
                return std::make_pair(true, up.second);
            }
            return std::make_pair(false, std::string("No model is ready to slice."));
        });
    });
    connect(d->stateBtn, &QPushButton::clicked, this, [this]() {
        d->run("Reading the print state...", [](ss::DuetClient& c, const std::string& pw) -> std::pair<bool, std::string> {
            auto conn = c.connect(pw);
            if (!conn.first) return conn;
            auto st = c.getStatus();
            if (st.first) return std::make_pair(true, std::string("Print status: ") + st.second);
            return std::make_pair(false, st.second);
        });
    });
}

DuetWindow::~DuetWindow() {
    d->alive->store(false);
}
