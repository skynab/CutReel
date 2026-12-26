// The Third-Party Licences window, opened from the real window's menu bar.

#include <QAction>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QStringList>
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
