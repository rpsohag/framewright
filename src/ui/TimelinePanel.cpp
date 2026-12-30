#include "ui/TimelinePanel.h"

#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/TimelineView.h"
#include "ui/Widgets.h"

#include <QHBoxLayout>
#include <QMenu>
#include <cmath>

namespace fw {

TimelinePanel::TimelinePanel(Controller* c, QWidget* parent) : QFrame(parent)
{
    setObjectName("panel");
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    m_view = new TimelineView(c);
    auto& A = c->actions;
    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(8, 6, 10, 4);
    bar->setSpacing(2);
    const auto separator = [bar] {
        auto* s = new QFrame;
        s->setFixedSize(1, 18);
        s->setStyleSheet("background: #3a3d46;");
        bar->addSpacing(5);
        bar->addWidget(s);
        bar->addSpacing(5);
    };
    for (auto* a : {A.undo, A.redo}) bar->addWidget(actionButton(a));
    separator();
    for (auto* a : {A.split, A.trimLeft, A.trimRight, A.remove}) bar->addWidget(actionButton(a));
    bar->addWidget(actionButton(A.removeSilence));
    separator();
    bar->addWidget(actionButton(A.addText));
    auto* add = iconButton("add-track", "Add a track");
    add->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(add);
    menu->addAction(A.addVideoTrack);
    menu->addAction(A.addAudioTrack);
    add->setMenu(menu);
    bar->addWidget(add);
    bar->addStretch();
    bar->addWidget(actionButton(A.snap));
    separator();
    bar->addWidget(actionButton(A.zoomOut));
    auto* zoom = new QSlider(Qt::Horizontal);
    zoom->setRange(0, 1000);
    zoom->setFixedWidth(110);
    zoom->setToolTip("Timeline zoom (Ctrl + mouse wheel)");
    zoom->setAccessibleName("Timeline zoom");
    // Logarithmic, so each step feels the same.
    const double ratio = std::log(TimelineView::kMaxPps / TimelineView::kMinPps);
    const auto sync = [zoom, ratio](double pps) {
        const QSignalBlocker b(zoom);
        zoom->setValue(int(std::lround(std::log(pps / TimelineView::kMinPps) / ratio * 1000)));
    };
    sync(m_view->pixelsPerSecond());
    connect(m_view, &TimelineView::zoomChanged, this, sync);
    connect(zoom, &QSlider::valueChanged, this, [this, ratio](int v) { m_view->setPixelsPerSecond(TimelineView::kMinPps * std::exp(v / 1000.0 * ratio)); });
    bar->addWidget(zoom);
    bar->addWidget(actionButton(A.zoomIn));
    bar->addWidget(actionButton(A.zoomFit));
    l->addLayout(bar);
    l->addWidget(m_view, 1);
}

} // namespace fw
