// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "util/StreamLink.hpp"

#include "Application.hpp"
#include "common/LinkParser.hpp"
#include "common/QLogging.hpp"
#include "common/Version.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"
#include "widgets/dialogs/QualityPopup.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/Window.hpp"

#include <QMessageBox>
#include <memory>
#include <QFileInfo>
#include <QProcess>
#include <QStringBuilder>

#include <functional>

namespace {

using namespace chatterino;

QString getStreamlinkPath()
{
    if (getSettings()->streamlinkUseCustomPath)
    {
        const QString path = getSettings()->streamlinkPath;
        return path.trimmed() % "/" % STREAMLINK_BINARY_NAME;
    }

    return STREAMLINK_BINARY_NAME.toString();
}

void showStreamlinkError(const QString &message, const QByteArray &details = {})
{
    auto *box = new QMessageBox(QMessageBox::Warning, "Streamlink error",
        message, QMessageBox::Ok, &getApp()->getWindows()->getMainWindow());
    box->setTextFormat(Qt::PlainText);
    box->setDetailedText(QString::fromUtf8(details));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

using StreamlinkResult = std::function<void(int, QProcess::ExitStatus, QByteArray)>;

QProcess *createStreamlinkProcess(StreamlinkResult result)
{
    auto *p = new QProcess(&getApp()->getWindows()->getMainWindow());
    p->setObjectName("ChatterinoStreamlink");
    const auto path = getStreamlinkPath();
    if (Version::instance().isFlatpak())
    {
        p->setProgram("flatpak-spawn");
        p->setArguments({"--host", path});
    }
    else
    {
        p->setProgram(path);
    }
    p->setProcessChannelMode(QProcess::MergedChannels);
    auto output = std::make_shared<QByteArray>();
    auto drain = [p, output] {
        constexpr qsizetype limit = 16384;
        output->append(p->readAllStandardOutput());
        if (output->size() > limit)
            output->remove(0, output->size() - limit);
    };
    QObject::connect(p, &QProcess::readyReadStandardOutput, p, drain);
    QObject::connect(p, &QProcess::errorOccurred, p, [p](auto error) {
        if (error == QProcess::FailedToStart)
        {
            showStreamlinkError("Unable to start Streamlink. Check its installation and configured directory.");
            p->deleteLater();
        }
    });
    QObject::connect(p, &QProcess::finished, p,
        [p, output, drain, result = std::move(result)](int code, QProcess::ExitStatus status) {
            drain();
            result(code, status, *output);
            p->deleteLater();
        });
    return p;
}

}  // namespace

namespace chatterino {

void getStreamQualities(const QString &channelURL,
                        std::function<void(QStringList)> cb)
{
    auto *p = createStreamlinkProcess([cb = std::move(cb)](
        int, QProcess::ExitStatus status, QByteArray output) {
        // The intentionally invalid default quality may exit nonzero even
        // when Streamlink has successfully enumerated available streams.
        const auto lines = QString::fromUtf8(output).split('\n');
        QStringList options;
        for (const auto &line : lines)
        {
            const auto trimmed = line.trimmed();
            if (!trimmed.startsWith("Available streams: "))
                continue;
            for (auto option : trimmed.sliced(19).split(", "))
            {
                if (option == "best)")
                    continue;
                const auto suffix = option.indexOf(" (");
                if (suffix >= 0)
                    option.truncate(suffix);
                option = option.trimmed();
                if (!option.isEmpty() && !options.contains(option))
                    options.prepend(option);
            }
        }
        if (status == QProcess::NormalExit && !options.isEmpty())
            cb(options);
        else
            showStreamlinkError("Could not retrieve available stream qualities.", output);
    });

    p->setArguments(p->arguments() +
                    QStringList{channelURL, "--default-stream=KKona"});

    p->start();
}

void openStreamlink(const QString &url, const QString &quality,
                    QStringList extraArguments)
{
    auto *proc = createStreamlinkProcess([](int code, QProcess::ExitStatus status, QByteArray output) {
        if (status != QProcess::NormalExit || code != 0)
            showStreamlinkError("Streamlink exited unsuccessfully.", output);
    });
    auto arguments = proc->arguments()
                     << std::move(extraArguments) << url << quality;

    // Remove empty arguments before appending additional streamlink options
    // as the options might purposely contain empty arguments
    arguments.removeAll(QString());

    QString additionalOptions = getSettings()->streamlinkOpts.getValue();
    arguments << QProcess::splitCommand(additionalOptions);

    proc->setArguments(arguments);
    proc->start();
}

void openStreamlinkForChannelOrUrl(const QString &channelOrUrl,
                                   QStringView prefixURL)
{
    static const QString INFO_TEMPLATE("Opening %1 in Streamlink ...");

    SplitContainer *currentPage = getApp()
                                      ->getWindows()
                                      ->getLastSelectedWindow()
                                      ->getNotebook()
                                      .getSelectedPage();
    if (currentPage != nullptr)
    {
        auto *currentSplit = currentPage->getSelectedSplit();
        if (currentSplit != nullptr)
        {
            currentSplit->getChannel()->addSystemMessage(
                INFO_TEMPLATE.arg(channelOrUrl));
        }
    }

    QString url;
    if (linkparser::parse(channelOrUrl).has_value())
    {
        url = channelOrUrl;
    }
    else
    {
        url = prefixURL % channelOrUrl;
    }

    auto preferredQuality = getSettings()->preferredQuality.getEnum();

    if (preferredQuality == StreamLinkPreferredQuality::Choose)
    {
        getStreamQualities(url, [=](QStringList qualityOptions) {
            QualityPopup::showDialog(url, qualityOptions);
        });

        return;
    }

    QStringList args;

    // Quality converted from Chatterino format to Streamlink format
    QString quality;
    // Streamlink qualities to exclude
    QString exclude;

    if (preferredQuality == StreamLinkPreferredQuality::High)
    {
        exclude = ">720p30";
        quality = "high,best";
    }
    else if (preferredQuality == StreamLinkPreferredQuality::Medium)
    {
        exclude = ">540p30";
        quality = "medium,best";
    }
    else if (preferredQuality == StreamLinkPreferredQuality::Low)
    {
        exclude = ">360p30";
        quality = "low,best";
    }
    else if (preferredQuality == StreamLinkPreferredQuality::AudioOnly)
    {
        quality = "audio,audio_only";
    }
    else
    {
        quality = "best";
    }
    if (!exclude.isEmpty())
    {
        args << "--stream-sorting-excludes" << exclude;
    }

    openStreamlink(url, quality, args);
}

}  // namespace chatterino
