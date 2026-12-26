// The Third-Party Licences window: what CutReel is made of, and on what terms.

#include "ThirdPartyLicences.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QHeaderView>
#include <QLabel>
#include <QSplitter>
#include <QStringList>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QtGlobal>
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "zaro/Licences.h"
#include "zaro/Notices.h"
#include "zaro/Version.h"
#include "zaro/platform/ffmpeg/FFmpegBuild.h"
#include "zaro/ui/ThirdParty.h"

#include "About.h"

namespace zaro::app {
namespace {

QString fromView(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QString fromString(const std::string& text) {
    return QString::fromStdString(text);
}

using Component = ThirdPartyLicences::Component;

/// What the window lists: CutReel itself first, then the notice's components,
/// with the package's own notice of what it bundled, if it has one, before
/// what is used only to build.
std::vector<Component> components(const QString& bundledNotice) {
    std::vector<Component> out;
    {
        ui::ThirdPartyEntry self;
        self.group = "This program";
        self.name = std::string{kAppName};
        self.url = sourceUrl().toStdString();
        self.version = std::string{kVersion};
        self.licence = "GPL-3.0-or-later as built; Apache-2.0 as source";
        self.texts = {"GPL-3.0.txt", "LICENSE"};
        self.detailHeading = "What it is";
        self.detail =
            "This build is GPL because it includes x264, x265 and a GPL build of FFmpeg. "
            "CutReel's own source is Apache-2.0.";
        out.push_back({std::move(self), {}});
    }
    for (ui::ThirdPartyEntry& entry : ui::thirdPartyEntries(kThirdPartyNotices)) {
        out.push_back({std::move(entry), {}});
    }

    QFile file(bundledNotice);
    if (bundledNotice.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return out;
    }
    const QByteArray bytes = file.readAll();
    const QString dir = QFileInfo(bundledNotice).absolutePath();
    std::vector<Component> bundled;
    for (ui::ThirdPartyEntry& entry : ui::thirdPartyEntries(
             std::string_view{bytes.constData(), static_cast<std::size_t>(bytes.size())})) {
        bundled.push_back({std::move(entry), dir});
    }
    const auto buildOnly = std::find_if(out.begin(), out.end(), [](const Component& c) {
        return c.entry.group.find("not shipped") != std::string::npos;
    });
    out.insert(buildOnly, std::make_move_iterator(bundled.begin()),
               std::make_move_iterator(bundled.end()));
    return out;
}

/// A text the package wrote beside its notice. Only from under that
/// directory: the notice names files there, and nothing else is its to show.
QString textOnDisk(const QString& dir, const std::string& file) {
    const QString path = QDir::cleanPath(dir + "/" + fromString(file));
    if (!path.startsWith(QDir::cleanPath(dir) + "/")) {
        return {};
    }
    QFile text(path);
    return text.open(QIODevice::ReadOnly) ? QString::fromUtf8(text.readAll()) : QString{};
}

std::string_view licenceText(std::string_view file) {
    for (const LicenceText& text : kLicenceTexts) {
        if (text.file == file) {
            return text.text;
        }
    }
    return {};
}

/// One licence text as the window shows it: a heading, the words, and a line
/// saying where they come from when that is not plain from the heading.
struct ShownText {
    QString heading;
    QString text;
    QString source;
};

std::vector<ShownText> textsOf(const Component& component) {
    const ui::ThirdPartyEntry& entry = component.entry;
    std::vector<ShownText> shown;
    // A component the notice names files for gets those, and only those: they
    // were chosen for it, and carry its own copyright lines.
    if (!entry.texts.empty()) {
        for (const std::string& file : entry.texts) {
            shown.push_back({fromString(file),
                             component.textDir.isEmpty() ? fromView(licenceText(file))
                                                         : textOnDisk(component.textDir, file),
                             {}});
        }
        return shown;
    }
    // Code inside Qt is named by its licence alone. Each identifier's standard
    // text, or the notice's quotation of one that has no identifier.
    static const std::vector<ui::QuotedLicence> kQuoted = ui::quotedLicences(kThirdPartyNotices);
    std::vector<std::string> seen;
    for (const std::string& id : ui::spdxIdentifiers(entry.licence)) {
        if (id.starts_with("LicenseRef-")) {
            for (const ui::QuotedLicence& quoted : kQuoted) {
                if (quoted.id == id) {
                    shown.push_back({fromString(id), fromString(quoted.text),
                                     "As Qt's software bill of materials gives it."});
                }
            }
            continue;
        }
        const std::string file = ui::standardTextFile(id);
        const std::string_view text = licenceText(file);
        if (text.empty() || std::find(seen.begin(), seen.end(), file) != seen.end()) {
            continue;
        }
        seen.push_back(file);
        shown.push_back({fromString(id), fromView(text),
                         "The licence's standard text. The copyright lines above are the "
                         "ones it refers to."});
    }
    return shown;
}

/// What the library in use says about itself, where it can be asked.
QString thisCopy(const ui::ThirdPartyEntry& entry) {
    if (entry.name.starts_with("FFmpeg")) {
        const platform::ffmpeg::FFmpegBuild build = platform::ffmpeg::ffmpegBuild();
        QStringList with;
        for (const std::string& name : build.externalLibraries) {
            with << fromString(name);
        }
        QString said =
            QString("FFmpeg %1, %2").arg(fromString(build.version), fromString(build.licence));
        if (!with.isEmpty()) {
            said += QString(", built with %1").arg(with.join(", "));
        }
        if (build.nonfree) {
            // Never expected, and never to go unremarked if it happens: a
            // nonfree FFmpeg makes the program impossible to hand on.
            said += ". <b>This FFmpeg was built nonfree, and may not be distributed.</b>";
        }
        return said;
    }
    if (entry.name.starts_with("Qt (")) {
        return QString("Qt %1").arg(QString::fromLatin1(qVersion()));
    }
    return {};
}

QString licenceLinks(const std::string& licence) {
    QStringList links;
    for (const std::string& id : ui::spdxIdentifiers(licence)) {
        // A LicenseRef is a text somebody wrote for the occasion, with no page
        // of its own; the notice reproduces it where it applies.
        if (id.starts_with("LicenseRef-")) {
            continue;
        }
        const QString name = fromString(id);
        links << QString("<a href=\"https://spdx.org/licenses/%1.html\">%1</a>").arg(name);
    }
    return links.join(", ");
}

QString detailHtml(const Component& component) {
    const ui::ThirdPartyEntry& entry = component.entry;
    QString html;
    html += QString("<h3>%1</h3>").arg(fromString(entry.name).toHtmlEscaped());
    if (!entry.url.empty()) {
        html += QString("<p><a href=\"%1\">%1</a></p>").arg(fromString(entry.url).toHtmlEscaped());
    }
    html += "<table cellspacing=\"4\">";
    const auto row = [&html](const QString& heading, const QString& value) {
        if (!value.isEmpty()) {
            html += QString("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(heading, value);
        }
    };
    row("Version", fromString(entry.version).toHtmlEscaped());
    row("Licence", fromString(entry.licence).toHtmlEscaped());
    row("Standard text", licenceLinks(entry.licence));
    row(fromString(entry.detailHeading).toHtmlEscaped(),
        entry.detailHeading == "In" ? QString("Qt %1").arg(fromString(entry.detail).toHtmlEscaped())
                                    : fromString(entry.detail).toHtmlEscaped());
    row("In this copy", thisCopy(entry));
    row("Source", entry.sourceUrl.empty() ? fromString(entry.source).toHtmlEscaped()
                                          : QString("<a href=\"%1\">%2</a>")
                                                .arg(fromString(entry.sourceUrl).toHtmlEscaped(),
                                                     fromString(entry.source).toHtmlEscaped()));
    html += "</table>";

    if (!entry.copyright.empty()) {
        html += "<h4>Copyright</h4><p>";
        for (const std::string& line : entry.copyright) {
            html += fromString(line).toHtmlEscaped() + "<br>";
        }
        html += "</p>";
    }
    for (const ShownText& shown : textsOf(component)) {
        const QString& text = shown.text;
        html += QString("<h4>%1</h4>").arg(shown.heading.toHtmlEscaped());
        if (!shown.source.isEmpty()) {
            html += QString("<p><i>%1</i></p>").arg(shown.source.toHtmlEscaped());
        }
        html += text.isEmpty() ? QString("<p>Not in this build.</p>")
                               // Wrapped, unlike <pre>: FFmpeg's statement has lines
                               // as long as paragraphs.
                               : QString(
                                     "<p style=\"white-space: pre-wrap; font-family: "
                                     "monospace\">%1</p>")
                                     .arg(text.toHtmlEscaped());
    }
    return html;
}

}  // namespace

QString bundledNoticePath() {
    const QString bin = QCoreApplication::applicationDirPath();
#ifdef Q_OS_MACOS
    return QDir::cleanPath(bin + "/../Resources/BUNDLED.md");
#else
    return QDir::cleanPath(bin + "/../share/doc/CutReel/BUNDLED.md");
#endif
}

ThirdPartyLicences::ThirdPartyLicences(QWidget* parent, const QString& bundledNotice)
    : QDialog(parent), components_(components(bundledNotice)) {
    setWindowTitle("Third-Party Licences");
    setObjectName("third-party-licences");

    auto* column = new QVBoxLayout(this);
    auto* intro = new QLabel(
        QString("<b>%1 %2</b> is distributed under the GNU General Public License, version 3 or "
                "later, and its own source under Apache-2.0. It is built from the work of the "
                "projects below: choose one to read its licence.<br>"
                "Complete source for this build, CutReel's and the libraries': "
                "<a href=\"%3\">%3</a>")
            .arg(fromView(kAppName), fromView(kVersion), releaseUrl()),
        this);
    intro->setWordWrap(true);
    intro->setTextFormat(Qt::RichText);
    intro->setOpenExternalLinks(true);
    column->addWidget(intro);

    auto* split = new QSplitter(Qt::Horizontal, this);
    list_ = new QTreeWidget(split);
    list_->setObjectName("third-party-list");
    list_->setColumnCount(3);
    list_->setHeaderLabels({"Component", "Version", "Licence"});
    list_->setRootIsDecorated(true);
    list_->setUniformRowHeights(true);

    QTreeWidgetItem* group = nullptr;
    std::string groupName;
    for (std::size_t index = 0; index < components_.size(); ++index) {
        const ui::ThirdPartyEntry& entry = components_[index].entry;
        if (group == nullptr || entry.group != groupName) {
            groupName = entry.group;
            group = new QTreeWidgetItem(list_, {fromString(groupName)});
            group->setFlags(Qt::ItemIsEnabled);
            group->setFirstColumnSpanned(true);
            QFont bold = group->font(0);
            bold.setBold(true);
            group->setFont(0, bold);
        }
        auto* item = new QTreeWidgetItem(
            group, {fromString(entry.name), fromString(entry.version), fromString(entry.licence)});
        item->setData(0, Qt::UserRole, static_cast<qulonglong>(index));
        item->setToolTip(0, fromString(entry.name));
        item->setToolTip(2, fromString(entry.licence));
    }
    list_->expandAll();
    list_->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    list_->setColumnWidth(0, 230);
    list_->setColumnWidth(1, 80);

    detail_ = new QTextBrowser(split);
    detail_->setObjectName("third-party-detail");
    detail_->setOpenExternalLinks(true);
    split->addWidget(list_);
    split->addWidget(detail_);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    column->addWidget(split, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    column->addWidget(buttons);

    connect(list_, &QTreeWidget::currentItemChanged, this, [this] { showSelected(); });
    choose(fromView(kAppName));
    resize(960, 640);
}

bool ThirdPartyLicences::choose(const QString& name) {
    for (int g = 0; g < list_->topLevelItemCount(); ++g) {
        QTreeWidgetItem* group = list_->topLevelItem(g);
        for (int i = 0; i < group->childCount(); ++i) {
            if (group->child(i)->text(0) == name) {
                list_->setCurrentItem(group->child(i));
                showSelected();
                return true;
            }
        }
    }
    return false;
}

void ThirdPartyLicences::showSelected() {
    const QTreeWidgetItem* item = list_->currentItem();
    if (item == nullptr || !item->data(0, Qt::UserRole).isValid()) {
        return;
    }
    const auto index = item->data(0, Qt::UserRole).toULongLong();
    if (index < components_.size()) {
        detail_->setHtml(detailHtml(components_[static_cast<std::size_t>(index)]));
    }
}

}  // namespace zaro::app
