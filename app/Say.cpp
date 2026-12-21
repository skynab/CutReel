#include "Say.h"

#include <QMessageBox>
#include <cstdio>
#include <utility>

namespace zaro::app {
namespace {

bool quiet = false;
Listening* listening = nullptr;

void writeOut(const QString& title, const QString& text) {
    // One line per message, prefixed, so a long run's output can be read and
    // grepped rather than picked apart.
    QString flattened = text;
    flattened.replace('\n', QStringLiteral(" · "));
    std::fprintf(stderr, "cutreel: %s: %s\n", title.toUtf8().constData(),
                 flattened.toUtf8().constData());
}

}  // namespace

void setQuiet(bool value) {
    quiet = value;
}

bool isQuiet() {
    return quiet;
}

Listening::Listening() : previous_{listening} {
    listening = this;
}

Listening::~Listening() {
    listening = previous_;
}

std::vector<Said> Listening::take() {
    return std::exchange(heard_, {});
}

void say(QWidget* parent, const QString& title, const QString& text) {
    if (listening != nullptr) {
        listening->heard_.push_back(Said{title, text, false});
        return;
    }
    if (quiet) {
        writeOut(title, text);
        return;
    }
    QMessageBox::information(parent, title, text);
}

void warn(QWidget* parent, const QString& title, const QString& text) {
    if (listening != nullptr) {
        listening->heard_.push_back(Said{title, text, true});
        return;
    }
    if (quiet) {
        writeOut(title, text);
        return;
    }
    QMessageBox::warning(parent, title, text);
}

}  // namespace zaro::app
