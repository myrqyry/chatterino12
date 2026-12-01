// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/highlights/Model.hpp"

#include "common/SignalVectorModel.hpp"
#include "controllers/highlights/types/AnyHighlight.hpp"  // IWYU pragma: keep
#include "util/StandardItemHelper.hpp"
#include "util/Variant.hpp"

#include <QPalette>
#include <QPointer>

namespace chatterino::highlights {

Model::Model(QObject *parent)
    : SignalVectorModel<AnyHighlight>(Column::COUNT, parent)
{
}

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
void Model::updateRow(const AnyHighlight &highlight,
                      std::vector<QStandardItem *> &row)
{
    auto soundIcon = [highlight] {
        if (shouldPlaySound(highlight))
        {
            return QIcon{":/chatterino7/buttons/music-note-1.svg"};
        }

        return QIcon{":/chatterino7/buttons/speaker-mute.svg"};
    }();

    auto enabled = isEnabled(highlight);

    QPalette palette;

    if (auto error = getError(highlight); !error.isEmpty())
    {
        // Highlight has an error
        row[Column::Name]->setData(error, Qt::ToolTipRole);
        row[Column::Enabled]->setData(error, Qt::ToolTipRole);

        QFont f;
        f.setStrikeOut(true);
        f.setItalic(hasUserDefinedName(highlight));
        row[Column::Name]->setData(f, Qt::FontRole);

        row[Column::Enabled]->setData("Error", Qt::EditRole);
    }
    else
    {
        row[Column::Name]->setData(QString{}, Qt::ToolTipRole);
        row[Column::Enabled]->setData(QString{}, Qt::ToolTipRole);

        QFont f;
        f.setItalic(hasUserDefinedName(highlight));
        row[Column::Name]->setData(f, Qt::FontRole);

        if (enabled)
        {
            // Highlight is enabled
            row[Column::Enabled]->setData("Enabled", Qt::EditRole);

            // Undim name
            const auto &b = palette.text();
            row[Column::Name]->setData(b, Qt::ForegroundRole);
        }
        else
        {
            // Highlight is disabled
            row[Column::Enabled]->setData("Disabled", Qt::EditRole);

            // Dim name
            const auto &b = palette.placeholderText();
            row[Column::Name]->setData(b, Qt::ForegroundRole);
        }
    }

    row[Column::Enabled]->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
                                   Qt::ItemIsUserCheckable);
    row[Column::Enabled]->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);

    auto backgroundColor = highlights::getBackgroundColor(highlight);
    if (backgroundColor && backgroundColor->isValid())
    {
        row[Column::Sound]->setData(*backgroundColor, Qt::BackgroundRole);
    }
    else
    {
        row[Column::Sound]->setData(QVariant(), Qt::BackgroundRole);
    }

    row[Column::Name]->setData(getIcon(highlight), Qt::DecorationRole);

    // Keep the type icon stable: asynchronous badge artwork must not
    // overwrite a reordered or replaced highlight row.

    setStringItem(row[Column::Name], getName(highlight), false);
    setStringItem(row[Column::Sound], "");
    row[Column::Sound]->setData(soundIcon, Qt::DecorationRole);
}

AnyHighlight Model::getItemFromRow(std::vector<QStandardItem *> &row,
                                   const AnyHighlight &original,
                                   std::optional<QModelIndex> index,
                                   std::optional<int> role)
{
    (void)original;  // unused

    auto item = row[Column::Enabled]->data(DATA_ROLE).value<AnyHighlight>();

    if (role.has_value() && role.value() == Qt::CheckStateRole &&
        index.has_value() && index.value().column() == Column::Enabled)
    {
        auto checkstate =
            row[Column::Enabled]->data(Qt::CheckStateRole).toBool();
        std::visit(variant::Overloaded{
                       [](InvalidHighlight & /*h*/) {
                           //
                       },
                       [checkstate](auto &&h) {
                           h.enabled = checkstate;
                       },
                   },
                   item);

        // Since the enabled flag is updated, force update DATA
        row[Column::Enabled]->setData(QVariant::fromValue(item), DATA_ROLE);
    }

    this->updateRow(item, row);

    return item;
}

void Model::getRowFromItem(const AnyHighlight &item,
                           std::vector<QStandardItem *> &row)
{
    row[Column::Enabled]->setData(QVariant::fromValue(item), DATA_ROLE);
    row[Column::Enabled]->setData(QVariant::fromValue(getID(item)), ID_ROLE);

    this->updateRow(item, row);
}
// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)

}  // namespace chatterino::highlights
