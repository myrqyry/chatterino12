// SPDX-License-Identifier: MIT
#pragma once

#include <QVBoxLayout>
#include <QWidget>

namespace chatterino {

// The notebook positions its children manually and has no layout-derived
// size hint. Supply the host with useful dimensions even before chat starts.
class DockContents final : public QWidget
{
public:
    explicit DockContents(QWidget *parent = nullptr) : QWidget(parent)
    {
        setObjectName("Chatterino7NativeContents");
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(0);
    }

    QSize minimumSizeHint() const override
    {
        return QSize(160, 120).expandedTo(QWidget::minimumSizeHint());
    }

    QSize sizeHint() const override
    {
        return QSize(340, 360).expandedTo(minimumSizeHint());
    }

    void setPrivacyWidget(QWidget *widget)
    {
        static_cast<QVBoxLayout *>(layout())->insertWidget(0,widget);
        updateGeometry();
    }

    void setChatWidget(QWidget *widget)
    {
        widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        layout()->addWidget(widget);
        updateGeometry();
    }
};

}  // namespace chatterino
