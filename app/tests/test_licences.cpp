// The Third-Party Licences window, opened from the real window's menu bar.

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <catch2/catch_test_macros.hpp>

#include "zaro/Version.h"

#include "../ThirdPartyLicences.h"
#include "GuiFixture.h"

TEST_CASE("The Help menu lists the libraries CutReel is made of, and their licences",
          "[gui][licences]") {
    auto& window = zaro::app::testing::gui();

    // In the menu, and enabled: the one place a person handed only the
    // program can find what it contains.
    QAction* item = nullptr;
    auto* bar = window.findChild<QMenuBar*>();
    REQUIRE(bar != nullptr);
    for (QAction* menu : bar->actions()) {
        if (menu->menu() == nullptr || menu->text() != "Help") {
            continue;
        }
        for (QAction* action : menu->menu()->actions()) {
            if (action->text() == "Third-Party Licences…") {
                item = action;
            }
        }
    }
    REQUIRE(item != nullptr);
    CHECK(item->isEnabled());

    zaro::app::ThirdPartyLicences licences{&window};
    licences.show();
    auto* list = licences.findChild<QTreeWidget*>("third-party-list");
    auto* detail = licences.findChild<QTextBrowser*>("third-party-detail");
    REQUIRE(list != nullptr);
    REQUIRE(detail != nullptr);

    // The source offer goes to this version's release page, which carries the
    // libraries' source as well as CutReel's.
    const QString release =
        QString("https://github.com/skynab/CutReel/releases/tag/v%1")
            .arg(QString::fromUtf8(zaro::kVersion.data(),
                                   static_cast<qsizetype>(zaro::kVersion.size())));
    bool offered = false;
    for (const QLabel* label : licences.findChildren<QLabel*>()) {
        offered = offered || label->text().contains(QString("href=\"%1\"").arg(release));
    }
    CHECK(offered);

    // Grouped as the notice is, with CutReel itself first.
    QStringList groups;
    int components = 0;
    for (int g = 0; g < list->topLevelItemCount(); ++g) {
        groups << list->topLevelItem(g)->text(0);
        components += list->topLevelItem(g)->childCount();
    }
    INFO(groups.join(" / ").toStdString());
    REQUIRE(groups.size() >= 4);
    CHECK(groups.first() == "This program");
    CHECK(groups.contains("What ships inside the binaries"));
    CHECK(groups.contains("Inside Qt"));
    CHECK(components > 45);

    // Opened on CutReel's own terms, both of them, in full.
    const QString own = detail->toPlainText();
    CHECK(own.contains("GNU GENERAL PUBLIC LICENSE"));
    CHECK(own.contains("Apache License"));

    // FFmpeg: the notice's licence, the full text, and what the copy in use
    // says about itself.
    REQUIRE(licences.choose("FFmpeg (GPL build)"));
    const QString ffmpeg = detail->toPlainText();
    CHECK(ffmpeg.contains("GPL-2.0-or-later"));
    CHECK(ffmpeg.contains("In this copy"));
    CHECK(ffmpeg.contains("libx264"));
    CHECK(ffmpeg.contains("FFmpeg.md"));
    CHECK(ffmpeg.contains("GNU GENERAL PUBLIC LICENSE"));

    // Code inside Qt: where it is, and whose.
    REQUIRE(licences.choose("HarfBuzz-NG"));
    const QString harfbuzz = detail->toPlainText();
    CHECK(harfbuzz.contains("Qt Gui"));
    CHECK(harfbuzz.contains("Google"));
    // And the words of its licence, the standard MIT text.
    CHECK(harfbuzz.contains("MIT License"));
    CHECK(harfbuzz.contains("Permission is hereby granted"));

    // Two licences, two texts; and one with no SPDX identifier, quoted.
    REQUIRE(licences.choose("LibJPEG-turbo"));
    const QString jpeg = detail->toPlainText();
    CHECK(jpeg.contains("Independent JPEG Group License"));
    CHECK(jpeg.contains("Redistribution and use in source and binary forms"));
    REQUIRE(licences.choose("PCRE2"));
    CHECK(detail->toPlainText().contains("EXEMPTION FOR BINARY LIBRARY-LIKE PACKAGES"));

    CHECK_FALSE(licences.choose("Not a library"));
    licences.close();
}

namespace {

void writeFile(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

}  // namespace

TEST_CASE("A package's notice of what it bundled is listed, with its texts from disk",
          "[gui][licences]") {
    auto& window = zaro::app::testing::gui();
    QTemporaryDir doc;
    REQUIRE(doc.isValid());
    // As scripts/bundled_notices.py lays it out in share/doc/CutReel.
    const QString notice = doc.filePath("BUNDLED.md");
    writeFile(notice,
              "# What this package carries from Ubuntu 24.04\n\n"
              "## Bundled from Ubuntu 24.04.3 LTS\n\n"
              "| Component | Version | Licence | Full text | Source | What it does here |\n"
              "|---|---|---|---|---|---|\n"
              "| [libvpx9](https://www.webmproject.org/) | 1.14.0 | BSD-3-clause, ISC | "
              "`licenses/bundled/libvpx9.txt` | "
              "[libvpx 1.14.0](https://launchpad.net/ubuntu/+source/libvpx/1.14.0) | "
              "Provides libvpx.so.9 |\n"
              "| libsneaky | 1 | MIT | `../outside.txt` | | Names a file outside |\n");
    writeFile(doc.filePath("licenses/bundled/libvpx9.txt"),
              "Copyright: 2010, The WebM Project authors\nLicense: BSD-3-clause\n");
    writeFile(QDir(doc.path()).absoluteFilePath("../outside.txt"), "not the package's to show");

    zaro::app::ThirdPartyLicences licences{&window, notice};
    licences.show();
    auto* list = licences.findChild<QTreeWidget*>("third-party-list");
    auto* detail = licences.findChild<QTextBrowser*>("third-party-detail");
    REQUIRE(list != nullptr);
    REQUIRE(detail != nullptr);

    // A group of its own, after what ships inside the binaries and before what
    // is only used to build them.
    QStringList groups;
    for (int g = 0; g < list->topLevelItemCount(); ++g) {
        groups << list->topLevelItem(g)->text(0);
    }
    const auto bundled = groups.indexOf("Bundled from Ubuntu 24.04.3 LTS");
    REQUIRE(bundled > 0);
    CHECK(bundled < groups.indexOf("Used to build and test, but not shipped"));

    REQUIRE(licences.choose("libvpx9"));
    const QString vpx = detail->toPlainText();
    CHECK(vpx.contains("The WebM Project authors"));
    CHECK(vpx.contains("Provides libvpx.so.9"));
    CHECK(vpx.contains("libvpx 1.14.0"));
    CHECK(detail->toHtml().contains("https://launchpad.net/ubuntu/+source/libvpx/1.14.0"));

    // A name that leads out of the notice's directory shows nothing.
    REQUIRE(licences.choose("libsneaky"));
    CHECK_FALSE(detail->toPlainText().contains("not the package's to show"));
    QFile::remove(QDir(doc.path()).absoluteFilePath("../outside.txt"));

    // Without a notice, as on Windows and in a build tree, the list is the
    // compiled-in one alone.
    zaro::app::ThirdPartyLicences plain{&window, doc.filePath("missing.md")};
    CHECK_FALSE(plain.choose("libvpx9"));
    CHECK(plain.choose("HarfBuzz-NG"));
}
